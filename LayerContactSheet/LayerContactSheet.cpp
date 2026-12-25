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
 * OFX LayerContactSheet plugin.
 * LayerContactSheet between inputs.
 */

#include <string>
#include <algorithm>
#include <climits>
#include <cmath>
#include <optional>
#include <vector>

#ifdef __APPLE__
#ifndef GL_SILENCE_DEPRECATION
#define GL_SILENCE_DEPRECATION // Yes, we are still doing OpenGL 2.1
#endif
#include <OpenGL/gl.h>
#else
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <GL/gl.h>
#endif


#include "ofxsMacros.h"
#include "ofxNatron.h"
#include "ofxsCopier.h"
#include "ofxsCoords.h"
#include "ofxsFilter.h"
#include "../ContactSheet/ContactSheetLayout.h"
#include "ofxsOGLTextRenderer.h"
#include "ofxsOverlayDraw.h"

#ifdef OFX_EXTENSIONS_NUKE
#include "nuke/fnOfxExtensions.h"
#endif

using namespace OFX;


OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "LayerContactSheetOFX"
#define kPluginGrouping "Merge"
#define kPluginDescription \
    "Make a contact sheet from all layers."
#define kPluginDescriptionLayerOrder \
    "The color layer comes first, then depth, the motion vectors, the disparities and the masks, then the other layers."
#define kPluginIdentifier "net.sf.openfx.LayerContactSheetOFX"
#define kPluginVersionMajor 2 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 1 // Increment this when you have fixed a bug or made it faster.
#define kPluginVersionMinorV1 1 // the minor version of the obsolete version 1
// 2.1: as ContactSheet 2.1, each cell is drawn at its whole-pixel place, clipped to itself, when the cells don't
//      divide the sheet (2.0 repeated each cell's content across columns and rows of a fractional size), and a
//      magnified layer is filtered at the exact sample positions (2.0 rounded them to 1/64 of an input pixel)
// 2.0: the cells of ContactSheet 2 (a whole number of pixels, the gap on their left and bottom sides and on
//      the right and top sides of the sheet) and its cubic filter; the standard layers first; Automatic
//      Rows/Columns gives the smallest number of columns whose rows fit in the height of the sheet; the Snake
//      column order. Version 1 is kept for the projects that use it.
// 1.1: an empty source format no longer gives NaN cell sizes and image areas (NaN audit);
//      renders on hosts without the plane suite (e.g. OFX 1.4 hosts), with the colour plane only;
//      in the filter context, Source is RGBA, so that the RGBA Output has the components of Source, as the
//      OpenFX spec mandates (issue #190); images with padded rows or negative row bytes
//      (kOfxImagePropRowBytes) are drawn correctly instead of skewed or out of bounds (issue #232)

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

#define kParamResolution "resolution"
#define kParamResolutionLabel "Resolution"
#define kParamResolutionHint \
    "Resolution of the output image, in pixels."

#define kParamRowsColumns "rowsColumns"
#define kParamRowsColumnsLabel "Rows/Columns"
#define kParamRowsColumnsHint \
    "How many rows and columns in the grid where the input images or frames are arranged."

#define kParamAutoDims "autoDims"
#define kParamAutoDimsLabel "Automatic Rows/Columns"
#define kParamAutoDimsHint \
    "Automatically sets the number of rows/columns to display all layers: the smallest number of columns such that " \
    "enough rows of cells of the shape of the Source fit in the height of the sheet."

#define kParamGap "gap"
#define kParamGapLabel "Gap"
#define kParamGapHint \
"Gap in pixels between the layers, and around the sheet."

#define kParamCenter "center"
#define kParamCenterLabel "Center"
#define kParamCenterHint \
"Center each input/frame within its cell."

#define kParamRowOrder "rowOrder"
#define kParamRowOrderLabel "Row Order"
#define kParamRowOrderHint \
"How image rows are populated."
#define kParamRowOrderOptionTopBottom "TopBottom", "From top to bottom row.", "topbottom"
#define kParamRowOrderOptionBottomTop "BottomTop", "From bottom to top row.", "bottomtop"
enum RowOrderEnum {
    eRowOrderTopBottom = 0,
    eRowOrderBottomTop,
};

#define kParamColumnOrder "colOrder"
#define kParamColumnOrderLabel "Column Order"
#define kParamColumnOrderHint \
"How image columns are populated."
#define kParamColumnOrderOptionLeftRight "LeftRight", "From left to right column.", "leftright"
#define kParamColumnOrderOptionRightLeft "RightLeft", "From right to left column.", "rightleft"
#define kParamColumnOrderOptionSnake "Snake", "Rows alternate their direction: the first row filled (the top or the bottom one, see Row Order) from left to right, the next one from right to left, and so on.", "snake"
enum ColumnOrderEnum {
    eColumnOrderLeftRight = 0,
    eColumnOrderRightLeft,
    eColumnOrderSnake, // version 2
};

#define kParamShowLayerNames "showLayerNames"
#define kParamShowLayerNamesLabel "Show Layer Names"
#define kParamShowLayerNamesHint \
"Display the layer name in the bottom left of each frame (in the viewer: the names are not in the rendered image)."

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class LayerContactSheetPlugin
    : public OFX::ImageEffect
{
public:
    /** @brief ctor */
    LayerContactSheetPlugin(OfxImageEffectHandle handle, unsigned majorVersion);

    // The format of the Source
    struct SourceFormat
    {
        OfxRectI format = {0, 0, 0, 0}; // in pixels of the Source
        double par = 1.;
        OfxRectD canonical = {0., 0., 0., 0.};
    };

    // The sheet at a given time: its cells, and what goes in them
    struct Sheet
    {
        OfxRectD rod = {0., 0., 0., 0.}; // the sheet, in canonical coordinates
        double dstPar = 1.;
        ContactSheet::Grid grid;
        int gap = 0;
        bool center = false;
        SourceFormat sf;
        std::vector<std::string> planes; // the layers of the Source, in the order of the cells
    };

    Sheet getSheet(double time) const;

    // The lower left corner of the picture of a layer, in canonical coordinates.
    // Return false if the layer has no cell, or no picture in it.
    bool layerCorner(const Sheet& sheet, std::size_t layer, OfxPointD* corner) const;

private:
    /* Override the render */
    virtual void render(const OFX::RenderArguments &args) OVERRIDE FINAL;

    // override the roi call
    virtual void getRegionsOfInterest(const OFX::RegionsOfInterestArguments &args, OFX::RegionOfInterestSetter &rois) OVERRIDE FINAL;
    virtual bool getRegionOfDefinition(const OFX::RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;

    /** Override the get frames needed action */
    //virtual void getFramesNeeded(const OFX::FramesNeededArguments &args, OFX::FramesNeededSetter &frames) OVERRIDE FINAL;

    /** @brief get the clip preferences */
    virtual void getClipPreferences(OFX::ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;
#ifdef OFX_EXTENSIONS_NUKE
    virtual OfxStatus getClipComponents(const ClipComponentsArguments& args, ClipComponentsSetter& clipComponents) OVERRIDE FINAL;
#endif

    /** @brief called when a clip has just been changed in some way (a rewire maybe) */
    virtual void changedClip(const InstanceChangedArgs &args, const std::string &clipName) OVERRIDE FINAL;
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;
    /** @brief The sync private data action, called when the effect needs to sync any private data to persistent parameters */
    virtual void syncPrivateData(void) OVERRIDE FINAL
    {
        updateGUI();
    }

private:

    void updateGUI();

    // do not need to delete these, the ImageEffect is managing them for us
    Clip* _dstClip;
    Clip* _srcClip;
    Int2DParam *_resolution;
    Int2DParam* _rowsColumns;
    BooleanParam* _autoDims;
    IntParam* _gap;
    BooleanParam* _center;
    ChoiceParam* _rowOrder;
    ChoiceParam* _colOrder;
    BooleanParam* _showLayerNames;
    const unsigned _majorVersion;
};

LayerContactSheetPlugin::LayerContactSheetPlugin(OfxImageEffectHandle handle,
                                                 unsigned majorVersion)
    : ImageEffect(handle)
    , _dstClip(NULL)
    , _srcClip(NULL)
    , _resolution(NULL)
    , _rowsColumns(NULL)
    , _autoDims(NULL)
    , _gap(NULL)
    , _center(NULL)
    , _rowOrder(NULL)
    , _colOrder(NULL)
    , _showLayerNames(NULL)
    , _majorVersion(majorVersion)
{
    _dstClip = fetchClip(kOfxImageEffectOutputClipName);
    assert( _dstClip && (!_dstClip->isConnected() || _dstClip->getPixelComponents() == OFX::ePixelComponentAlpha || _dstClip->getPixelComponents() == OFX::ePixelComponentRGB || _dstClip->getPixelComponents() == OFX::ePixelComponentRGBA) );
    _srcClip = fetchClip(kOfxImageEffectSimpleSourceClipName);
    assert(_srcClip);
    _resolution  = fetchInt2DParam(kParamResolution);
    _rowsColumns = fetchInt2DParam(kParamRowsColumns);
    assert(_resolution && _rowsColumns);
    _autoDims = fetchBooleanParam(kParamAutoDims);
    _gap = fetchIntParam(kParamGap);
    _center = fetchBooleanParam(kParamCenter);
    _rowOrder = fetchChoiceParam(kParamRowOrder);
    _colOrder = fetchChoiceParam(kParamColumnOrder);
    _showLayerNames = fetchBooleanParam(kParamShowLayerNames);

    // finally
    syncPrivateData();
}

// The name of a layer, from the identifier of its plane: the name of a custom plane of the host (see
// kNatronOfxImageComponentsPlaneName in ofxNatron.h), or what follows "uk.co.thefoundry.OfxImagePlane"
// (see fnOfxExtensions.h).
static std::string
layerName(const std::string& plane)
{
#ifdef OFX_EXTENSIONS_NATRON
    {
        std::string name, label, channelsLabel;
        std::vector<std::string> channels;
        if ( extractCustomPlane(plane, &name, &label, &channelsLabel, &channels) ) {
            return name;
        }
    }
#endif
    const std::string fn("uk.co.thefoundry.OfxImagePlane");
    if (plane.compare(0, fn.size(), fn) == 0) {
        const std::string name = plane.substr( fn.size() );

        return (name == "Colour") ? "Color" : name; // US English
    }

    return plane;
}

// LayerContactSheet 2: the standard layers come first, in this order (color, depth, the motion vectors, the
// disparities, the masks; the names that the planes of a host have for them are at the same rank), then the
// others in the order of the host.
static int
standardLayerRank(const std::string& name)
{
    static const char* const order[][3] = {
        {"Color", "rgba", ""}, {"depth", "Depth", ""}, {"motion", "", ""}, {"forward", "ForwardMotionVector", "Forward"},
        {"backward", "BackMotionVector", "Backward"}, {"disparity", "", ""}, {"disparityL", "StereoDisparityLeft", "DisparityLeft"},
        {"disparityR", "StereoDisparityRight", "DisparityRight"}, {"mask", "", ""}, {"rotopaint_mask", "", ""},
        {"mask_planartrack", "", ""}, {"mask_splinewarp", "", ""}
    };
    const int count = (int)( sizeof(order) / sizeof(order[0]) );
    for (int i = 0; i < count; ++i) {
        for (int j = 0; j < 3; ++j) {
            if (name == order[i][j]) {
                return i;
            }
        }
    }

    return count;
}

// LayerContactSheet 2, Automatic Rows/Columns: the smallest number of columns such that the rows of cells of the
// shape of the Source that fit in the height of the sheet hold the n layers; then no more rows than needed.
// The order of operations, in double precision, matters: 320 x 180 layers in a 320 x 180 sheet make 4 x 2
// cells for 7 layers, where 3 columns have room for 2 rows only (180 / ((320 / 3) / (320 / 180.)) is just
// under 3).
// If not even one row of n cells fits in the height of the sheet, there is one row, of the smallest number of
// columns whose cells fit (more than n).
// w x h is the sheet and sw x sh the Source, in canonical coordinates.
static void
autoRowsColumns(std::size_t n,
                double w,
                double h,
                double sw,
                double sh,
                int* rows,
                int* columns)
{
    *rows = *columns = 1;
    if ( (n < 1) || !(w > 0.) || !(h > 0.) || !(sw > 0.) || !(sh > 0.) ) {
        return;
    }
    const double aspect = sw / sh;
    const auto fits = [&](int c) {
        const double cellHeight = (w / c) / aspect;
        const double fit = std::floor(h / cellHeight); // the rows that fit

        return c * fit >= n;
    };
    const int maxColumns = ( n < static_cast<std::size_t>(INT_MAX) ) ? static_cast<int>(n) : INT_MAX;
    int c = 1;
    while ( (c < maxColumns) && !fits(c) ) {
        ++c;
    }
    if ( (c == maxColumns) && !fits(c) && (c < INT_MAX) ) {
        // one row: one cell fits for c >= w / (h * aspect); start just below it, for the rounding
        const double first = std::ceil( w / (h * aspect) ) - 1.;
        c = (first < INT_MAX) ? (std::max)( c + 1, static_cast<int>(first) ) : INT_MAX;
        while ( (c < INT_MAX) && !fits(c) ) {
            ++c;
        }
    }
    *columns = c;
    *rows = static_cast<int>( (n + c - 1) / c );
}

LayerContactSheetPlugin::Sheet
LayerContactSheetPlugin::getSheet(double time) const
{
    Sheet s;
    int w, h;

    _resolution->getValueAtTime(time, w, h);
    s.dstPar = _dstClip->getPixelAspectRatio();
    const OfxPointD rs1 = {1., 1.};
    {
        const OfxRectI rodpixel = {0, 0, w, h};
        s.rod = Coords::formatToCanonical(rodpixel, s.dstPar);
    }
    s.gap = _gap->getValueAtTime(time);
    s.center = _center->getValueAtTime(time);
    if (_srcClip) {
        _srcClip->getFormat(s.sf.format);
        s.sf.par = _srcClip->getPixelAspectRatio();
        if ( OFX::Coords::rectIsEmpty(s.sf.format) ) {
            // no format is available, use the RoD instead
            s.sf.canonical = _srcClip->getRegionOfDefinition(time);
            if ( !OFX::Coords::rectIsEmpty(s.sf.canonical) && (s.sf.par > 0.) ) {
                Coords::toPixelEnclosing(s.sf.canonical, rs1, s.sf.par, &s.sf.format);
            } else {
                s.sf.format = OfxRectI{0, 0, 0, 0};
            }
        } else {
            s.sf.canonical = Coords::formatToCanonical(s.sf.format, s.sf.par);
        }
        _srcClip->getPlanesPresent(&s.planes);
    }
    if ( !fetchSuite(kFnOfxImageEffectPlaneSuite, 1, true) ) {
        // no plane suite (e.g. OFX 1.4 hosts): fetchImagePlane() can only fetch the colour plane
        s.planes.clear();
        if ( _srcClip && _srcClip->isConnected() ) {
            s.planes.push_back(kFnOfxImagePlaneColour);
        }
    }
    if (_majorVersion >= 2) {
        std::stable_sort( s.planes.begin(), s.planes.end(), [](const std::string& a, const std::string& b) {
            return standardLayerRank( layerName(a) ) < standardLayerRank( layerName(b) );
        } );
    }

    s.grid.topBottom = (_rowOrder->getValueAtTime(time) == eRowOrderTopBottom);
    const int colOrder = _colOrder->getValueAtTime(time);
    if (_majorVersion < 2) {
        // version 1 has no Snake: every value but LeftRight is RightLeft, as in 2.5.0
        s.grid.columnOrder = (colOrder == eColumnOrderLeftRight) ? ContactSheet::ColumnOrder::eLeftRight : ContactSheet::ColumnOrder::eRightLeft;
    } else {
        switch (colOrder) {
        case eColumnOrderRightLeft:
            s.grid.columnOrder = ContactSheet::ColumnOrder::eRightLeft;
            break;
        case eColumnOrderSnake:
            s.grid.columnOrder = ContactSheet::ColumnOrder::eSnake;
            break;
        default:
            s.grid.columnOrder = ContactSheet::ColumnOrder::eLeftRight;
            break;
        }
    }
    if ( !_autoDims->getValueAtTime(time) ) {
        _rowsColumns->getValueAtTime(time, s.grid.rows, s.grid.columns);
    } else {
        const std::size_t n = s.planes.size();
        const double rw = s.rod.x2 - s.rod.x1;
        const double rh = s.rod.y2 - s.rod.y1;
        const double sw = s.sf.canonical.x2 - s.sf.canonical.x1;
        const double sh = s.sf.canonical.y2 - s.sf.canonical.y1;
        if (_majorVersion >= 2) {
            autoRowsColumns(n, rw, rh, sw, sh, &s.grid.rows, &s.grid.columns);
        } else {
            // an empty output or source format gives one column (and not 0/0 or x/0)
            s.grid.columns = ( (rh * sw > 0.) && (rw * sh > 0.) ) ? (int)(std::max)( 1., std::floor( std::sqrt( (n * rw * sh) / (rh * sw) ) ) ) : 1;
            s.grid.rows = (int)std::ceil( n / (double) s.grid.columns );
        }
    }
    if (_majorVersion >= 2) {
        ContactSheet::setWholePixelCells(&s.grid, w, h, s.gap, s.dstPar);
    }

    return s;
} // LayerContactSheetPlugin::getSheet

bool
LayerContactSheetPlugin::layerCorner(const Sheet& sheet,
                                     std::size_t layer,
                                     OfxPointD* corner) const
{
    OfxRectD cellRoD;

    if ( !ContactSheet::cellRoD(layer, sheet.grid, sheet.rod, &cellRoD) ) {
        return false;
    }
    if (_majorVersion >= 2) {
        const std::optional<ContactSheet::Placement> placement =
            ContactSheet::placeInCell(sheet.sf.format, sheet.sf.par, cellRoD, sheet.gap, sheet.center, sheet.dstPar);
        if (!placement) {
            return false;
        }
        corner->x = placement->x0 * sheet.dstPar;
        corner->y = placement->y0;

        return true;
    }
    double f = 1;
    OfxRectD imageRoD = {0., 0., 0., 0.};
    ContactSheet::fitRod(sheet.sf.canonical, cellRoD, sheet.gap, sheet.center, &f, &imageRoD);
    corner->x = imageRoD.x1;
    corner->y = imageRoD.y1;

    return true;
}

void
LayerContactSheetPlugin::render(const OFX::RenderArguments &args)
{
    const double time = args.time;

    // do the rendering
    auto_ptr<Image> dst( _dstClip->fetchImage(time) );
    if ( !dst.get() ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    checkBadRenderScaleOrField(dst, args);
    // the output depth is the same for all the cells: check it once
    ContactSheet::checkImageFormat(*this, *dst);
    // clear the message of checkImageFormat() if a previous render posted it
    clearPersistentMessage();
    //PixelComponentEnum dstComponents  = dst->getPixelComponents();
    // clear the renderWindow
    fillBlack( *this, args.renderWindow, args.renderScale, dst.get() );

    const Sheet sheet = getSheet(time);
    const double dstPar = sheet.dstPar;
    OfxRectD renderWindowCanonical;
    Coords::toCanonical(args.renderWindow, args.renderScale, dstPar, &renderWindowCanonical);

    assert( kSupportsMultipleClipPARs   || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelDepth()       == _dstClip->getPixelDepth() );

    const std::vector<std::string>& planes = sheet.planes;
    for (std::size_t layer = 0; layer < planes.size(); ++layer) {
        OfxRectD cellRoD;
        if ( !ContactSheet::cellRoD(layer, sheet.grid, sheet.rod, &cellRoD) ) {
            continue;
        }
        if (_majorVersion >= 2) {
            const std::optional<ContactSheet::Placement> placement =
                ContactSheet::placeInCell(sheet.sf.format, sheet.sf.par, cellRoD, sheet.gap, sheet.center, dstPar);
            if ( !placement || !_srcClip || !_srcClip->isConnected() ) {
                continue;
            }
            if ( !ContactSheet::placementMeetsWindow(*placement, args.renderWindow, args.renderScale) ) {
                continue;
            }
            auto_ptr<const Image> src( _srcClip->fetchImagePlane( time, planes[layer].c_str() ) );
            if ( src.get() ) {
#             ifndef NDEBUG
                checkBadRenderScaleOrField(src, args);
#             endif
                ContactSheet::drawPlacement(*this, *src, dst.get(), *placement, sheet.sf.format, args.renderWindow, args.renderScale);
            }
            continue;
        }

        // and the four corners of the image area in the dest rod
        double f = 1;
        OfxRectD imageRoD = {0., 0., 0., 0.};
        ContactSheet::fitRod(sheet.sf.canonical, cellRoD, sheet.gap, sheet.center, &f, &imageRoD);

        //- intersect with the render window
        OfxRectD imageRoDClipped;
        if (Coords::rectIntersection(renderWindowCanonical, imageRoD, &imageRoDClipped)) {

            //render:
            //- get the the src Image
            auto_ptr<const Image> src( ( _srcClip && _srcClip->isConnected() ) ?
                                           _srcClip->fetchImagePlane(time, planes[layer].c_str()) : 0 );
            if ( !src.get() || !( _srcClip && _srcClip->isConnected() ) ) {
                // nothing to do
                return;
            } else {
#             ifndef NDEBUG
                checkBadRenderScaleOrField(src, args);
#             endif

                // dst is float (checked above), so this also checks that the depths match
                ContactSheet::checkImageFormat(*this, *src);
                //- draw it at the right place
                ContactSheet::drawImage(src.get(), dst.get(), imageRoD, args.renderScale, dstPar);
            }
        }
    }
}


// override the roi call
// Required if the plugin requires a region from the inputs which is different from the rendered region of the output.
// (this is the case here)
void
LayerContactSheetPlugin::getRegionsOfInterest(const OFX::RegionsOfInterestArguments &args,
                                   OFX::RegionOfInterestSetter &rois)
{
    const double time = args.time;

    // ask for the full format
    OfxRectD srcFormatCanonical;
    {
        OfxRectI srcFormat;
        _srcClip->getFormat(srcFormat);
        double srcPar = _srcClip->getPixelAspectRatio();
        if ( OFX::Coords::rectIsEmpty(srcFormat) ) {
            // no format is available, use the RoD instead
            srcFormatCanonical = _srcClip->getRegionOfDefinition(time);
        } else {
            srcFormatCanonical = Coords::formatToCanonical(srcFormat, srcPar);
        }
    }
    rois.setRegionOfInterest(*_srcClip, srcFormatCanonical);
}

bool
LayerContactSheetPlugin::getRegionOfDefinition(const OFX::RegionOfDefinitionArguments &args,
                                    OfxRectD &rod)
{
    const double time = args.time;
    int w, h;
    _resolution->getValueAtTime(time, w, h);
    const OfxRectI rodpixel = {0, 0, w, h};
    rod = Coords::formatToCanonical( rodpixel, _dstClip->getPixelAspectRatio() );

    return true;
}



/* Override the clip preferences */
void
LayerContactSheetPlugin::getClipPreferences(OFX::ClipPreferencesSetter & clipPreferences)
{
    updateGUI();

    OfxRectI format = {0, 0, 0, 0};
    _resolution->getValue(format.x2, format.y2);
    clipPreferences.setOutputFormat(format);
    //clipPreferences.setPixelAspectRatio(*_dstClip, par);
}

#ifdef OFX_EXTENSIONS_NUKE
OfxStatus
LayerContactSheetPlugin::getClipComponents(const ClipComponentsArguments& args,
                                           ClipComponentsSetter& clipComponents)
{
    // no pass-through
    clipComponents.setPassThroughClip(NULL, args.time, args.view);

    // produces RGBA only
    clipComponents.addClipPlane(*_dstClip, kFnOfxImagePlaneColour);

    // ask for the first rows * cols first components from the input
    std::vector<std::string> planes;
    _srcClip->getPlanesPresent(&planes);
    for (size_t layer = 0; layer < planes.size(); ++layer) {
        clipComponents.addClipPlane(*_srcClip, planes[layer]);
    }

    // kOfxStatOK: the host reads the planes and the pass-through clip set above only then (kOfxStatReplyDefault
    // tells it to use its defaults)
    return kOfxStatOK;
}
#endif

void
LayerContactSheetPlugin::changedClip(const InstanceChangedArgs & /*args*/,
                          const std::string & /*clipName*/)
{
}

void
LayerContactSheetPlugin::changedParam(const InstanceChangedArgs &/*args*/,
                           const std::string &paramName)
{
    if (paramName == kParamAutoDims) {
        updateGUI();
    }
}

void
LayerContactSheetPlugin::updateGUI()
{
    bool autoDims = _autoDims->getValue();
    _rowsColumns->setEnabled(!autoDims);
}

//////////// INTERACT

class LayerContactSheetInteract : public OverlayInteract {

public:
    LayerContactSheetInteract(OfxInteractHandle handle, ImageEffect* effect)
    : OverlayInteract(handle)
    , _effect( dynamic_cast<LayerContactSheetPlugin*>(effect) )
    , _showLayerNames(NULL)
    , _hiDPI(NULL)
    , _drawMode( OFX::ofxsOverlayDrawModeForNewInteract() )
    {
        assert(_effect);
        _showLayerNames = effect->fetchBooleanParam(kParamShowLayerNames);
        if ( effect->paramExists(kParamHiDPI) ) {
            _hiDPI = effect->fetchBooleanParam(kParamHiDPI);
            assert(_hiDPI);
            addParamToSlaveTo(_hiDPI);
        }
    }

private:
    // overridden functions from OFX::Interact to do things
    virtual bool draw(const OFX::DrawArgs &args) OVERRIDE FINAL;

private:
    LayerContactSheetPlugin* _effect; // the sheet is the effect's
    BooleanParam* _showLayerNames;
    BooleanParam* _hiDPI;
    OFX::OverlayDrawModeEnum _drawMode; // set by the descriptor that created the interact, see ofxsOverlayDraw.h

};

// draw the interact
bool
LayerContactSheetInteract::draw(const OFX::DrawArgs &args)
{
    const double time = args.time;

    if ( !_effect || !_showLayerNames->getValueAtTime(time) ) {
        return false;
    }
    const LayerContactSheetPlugin::Sheet sheet = _effect->getSheet(time);
    const std::vector<std::string>& planes = sheet.planes;

    // all drawing goes through d: OpenGL in V1 draws, the DrawSuite in V2 draws
    OverlayDraw d(args, _drawMode);
    if ( !d.canDraw() ) {
        return false; // V2 draw without a draw context, or V1 draw without OpenGL
    }

    bool hiDPI = _hiDPI ? _hiDPI->getValue() : false;
    //double screenPixelRatio = hiDPI ? 2 : 1;
#ifdef OFX_EXTENSIONS_NATRON
    //screenPixelRatio *= args.screenPixelRatio;
    hiDPI |= OverlayDraw::hostScreenPixelRatio(args) > 1;
#endif
    TextRenderer::Font font = hiDPI ? TextRenderer::FONT_TIMES_ROMAN_24 : TextRenderer::FONT_HELVETICA_12;

    OfxRGBColourD color = { 0.8, 0.8, 0.8 };
    getSuggestedColour(color);
    //const OfxPointD& pscale = args.pixelScale;
    GLdouble projection[16];
    d.glGetDoublev( GL_PROJECTION_MATRIX, projection);
    GLint viewport[4];
    d.glGetIntegerv(GL_VIEWPORT, viewport);
    OfxPointD shadow; // how much to translate GL_PROJECTION to get exactly one pixel on screen
    // 0 for a degenerate viewport or projection (inf, then inf - inf = NaN)
    {
        const double denx = projection[0] * viewport[2];
        const double deny = projection[5] * viewport[3];
        shadow.x = (denx != 0.) ? 2. / denx : 0.;
        shadow.y = (deny != 0.) ? 2. / deny : 0.;
    }

    for (std::size_t layer = 0; layer < planes.size(); ++layer) {
        const std::string name = layerName(planes[layer]);

        OfxPointD corner;
        if ( !_effect->layerCorner(sheet, layer, &corner) ) {
            continue;
        }

        // Draw everything twice
        // l = 0: shadow
        // l = 1: drawing
        // with the DrawSuite, no shadow (the host's job): only the drawing pass
        for (int l = d.usesDrawSuite() ? 1 : 0; l < 2; ++l) {
            // shadow (uses GL_PROJECTION)
            if ( !d.usesDrawSuite() ) {
                d.glMatrixMode(GL_PROJECTION);
                int direction = (l == 0) ? 1 : -1;
                // translate (1,-1) pixels
                d.glTranslated(direction * shadow.x, -direction * shadow.y, 0);
                d.glMatrixMode(GL_MODELVIEW); // Modelview should be used on Nuke
            }

            d.glColor3f( (float)color.r * l, (float)color.g * l, (float)color.b * l );

            d.bitmapString(corner.x, corner.y, name.c_str(), font); // DrawSuite: the host's font
        }
    }

    return true;
}



//////////// FACTORY

mDeclarePluginFactoryVersioned(LayerContactSheetPluginFactory, {}, {});

// draws through OverlayDraw: the DrawSuite in V2 draws, OpenGL (with shadows) in V1 draws
class LayerContactSheetOverlayDescriptor : public DefaultEffectOverlayDescriptorV2<LayerContactSheetOverlayDescriptor, LayerContactSheetInteract> {};

template<unsigned int majorVersion>
void
LayerContactSheetPluginFactory<majorVersion>::describe(OFX::ImageEffectDescriptor &desc)
{
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    if (majorVersion >= 2) {
        desc.setPluginDescription(kPluginDescription "\n" kPluginDescriptionLayerOrder);
    } else {
        desc.setPluginDescription(kPluginDescription);
    }
    if (majorVersion < kPluginVersionMajor) {
        desc.setIsObsolete(true);
    }

    // add the supported contexts
    desc.addSupportedContext(eContextGeneral);
    desc.addSupportedContext(eContextFilter);

    // add supported pixel depths
    //desc.addSupportedBitDepth(eBitDepthNone);
    //desc.addSupportedBitDepth(eBitDepthUByte);
    //desc.addSupportedBitDepth(eBitDepthUShort);
    //desc.addSupportedBitDepth(eBitDepthHalf);
    desc.addSupportedBitDepth(eBitDepthFloat);
    //desc.addSupportedBitDepth(eBitDepthCustom);
#ifdef OFX_EXTENSIONS_VEGAS
    //desc.addSupportedBitDepth(eBitDepthUByteBGRA);
    //desc.addSupportedBitDepth(eBitDepthUShortBGRA);
    //desc.addSupportedBitDepth(eBitDepthFloatBGRA);
#endif

    // set a few flags
    desc.setSingleInstance(false);
    desc.setHostFrameThreading(false);
    desc.setSupportsMultiResolution(kSupportsMultiResolution);
    desc.setSupportsTiles(kSupportsTiles);
    desc.setTemporalClipAccess(true);
    desc.setRenderTwiceAlways(false);
    desc.setSupportsMultipleClipPARs(kSupportsMultipleClipPARs);
    desc.setSupportsMultipleClipDepths(kSupportsMultipleClipDepths);
#ifdef OFX_EXTENSIONS_NUKE
    // Enable transform by the host.
    // It is only possible for transforms which can be represented as a 3x3 matrix.
    desc.setCanTransform(false);

    desc.setIsMultiPlanar(true);
    desc.setPassThroughForNotProcessedPlanes(ePassThroughLevelBlockAllNonRenderedPlanes);
#endif
    desc.setRenderThreadSafety(kRenderThreadSafety);
#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone);
#endif

    ofxsSetOverlayInteractDescriptorV2(desc, new LayerContactSheetOverlayDescriptor); // V2, and V1 with OpenGL (hasOpenGLDraw)
}

template<unsigned int majorVersion>
void
LayerContactSheetPluginFactory<majorVersion>::describeInContext(OFX::ImageEffectDescriptor &desc,
                                                                OFX::ContextEnum context)
{
    // Source clip only in the filter context
    // create the mandated source clip
    {
        ClipDescriptor *srcClip; 
        srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);
        srcClip->addSupportedComponent(ePixelComponentRGBA);
        if (context != eContextFilter) {
            // The Output is RGBA. In the filter context, "a plugin cannot change the component
            // type of the Output clip, it will always be the same as the Source clip"
            // (ofxImageEffectContexts.rst, The Filter Context): Source is RGBA there, and the host
            // maps the other components to RGBA ("it must map the clip to RGBA in a manner that is
            // transparent to the plugin", ofxClipPreferences.rst).
            srcClip->addSupportedComponent(ePixelComponentNone);
#ifdef OFX_EXTENSIONS_NATRON
            srcClip->addSupportedComponent(ePixelComponentXY);
#endif
            srcClip->addSupportedComponent(ePixelComponentRGB);
            srcClip->addSupportedComponent(ePixelComponentAlpha);
        }
        srcClip->setTemporalClipAccess(false);
        srcClip->setSupportsTiles(kSupportsTiles);
        srcClip->setIsMask(false);
    }

    // create the mandated output clip
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->setSupportsTiles(kSupportsTiles);

    // make some pages and to things in
    PageParamDescriptor *page = desc.definePageParam("Controls");

    // resolution
    {
        Int2DParamDescriptor *param = desc.defineInt2DParam(kParamResolution);
        param->setLabel(kParamResolutionLabel);
        param->setHint(kParamResolutionHint);
        param->setDefault(3072, 2048);
        param->setRange(1, 1, INT_MAX, INT_MAX);
        param->setDisplayRange(256, 256, 4096, 4096);
        param->setAnimates(false);
        desc.addClipPreferencesSlaveParam(*param);
        if (page) {
            page->addChild(*param);
        }
    }

    // rowsColumns
    {
        Int2DParamDescriptor *param = desc.defineInt2DParam(kParamRowsColumns);
        param->setLabel(kParamRowsColumnsLabel);
        param->setHint(kParamRowsColumnsHint);
        param->setDefault(3, 4);
        param->setRange(1, 1, INT_MAX, INT_MAX);
        param->setDisplayRange(1, 1, 32, 32);
        param->setAnimates(false);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }

    // autoDims
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamAutoDims);
        param->setLabel(kParamAutoDimsLabel);
        param->setHint(kParamAutoDimsHint);
        param->setAnimates(false);
        param->setDefault(true);
        if (page) {
            page->addChild(*param);
        }
    }

    // gap
    {
        IntParamDescriptor *param = desc.defineIntParam(kParamGap);
        param->setLabel(kParamGapLabel);
        param->setHint(kParamGapHint);
        param->setDefault(0);
        param->setRange(0, INT_MAX);
        param->setDisplayRange(0, 100);
        param->setAnimates(false);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (page) {
            page->addChild(*param);
        }
    }

    // center
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamCenter);
        param->setLabel(kParamCenterLabel);
        param->setHint(kParamCenterHint);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }

    // rowOrder
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamRowOrder);
        param->setLabel(kParamRowOrderLabel);
        param->setHint(kParamRowOrderHint);
        param->setAnimates(false);
        assert(param->getNOptions() == (int)eRowOrderTopBottom);
        param->appendOption(kParamRowOrderOptionTopBottom);
        assert(param->getNOptions() == (int)eRowOrderBottomTop);
        param->appendOption(kParamRowOrderOptionBottomTop);
        if (page) {
            page->addChild(*param);
        }
    }

    // colOrder
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamColumnOrder);
        param->setLabel(kParamColumnOrderLabel);
        param->setHint(kParamColumnOrderHint);
        param->setAnimates(false);
        assert(param->getNOptions() == (int)eColumnOrderLeftRight);
        param->appendOption(kParamColumnOrderOptionLeftRight);
        assert(param->getNOptions() == (int)eColumnOrderRightLeft);
        param->appendOption(kParamColumnOrderOptionRightLeft);
        if (majorVersion >= 2) {
            assert(param->getNOptions() == (int)eColumnOrderSnake);
            param->appendOption(kParamColumnOrderOptionSnake);
        }
        if (page) {
            page->addChild(*param);
        }
    }

    // showLayerNames
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamShowLayerNames);
        param->setLabel(kParamShowLayerNamesLabel);
        param->setHint(kParamShowLayerNamesHint);
        param->setAnimates(false);
        param->setEvaluateOnChange(false);
        if (page) {
            page->addChild(*param);
        }
    }

    // HiDPI
    hiDPIDescribeParams(desc, NULL, page);
} // LayerContactSheetPluginFactory::describeInContext

template<unsigned int majorVersion>
OFX::ImageEffect*
LayerContactSheetPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                             OFX::ContextEnum /*context*/)
{
    return new LayerContactSheetPlugin(handle, majorVersion);
}

static LayerContactSheetPluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)
static LayerContactSheetPluginFactory<1> p1(kPluginIdentifier, kPluginVersionMinorV1);
mRegisterPluginFactoryInstance(p1)

OFXS_NAMESPACE_ANONYMOUS_EXIT
