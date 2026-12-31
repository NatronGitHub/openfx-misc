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
 * OFX GridWarp plugin: warps an image from a source grid of Bézier patches to a destination grid, or morphs two
 * images. The grids are pools of animatable Double2D params (GridWarpMesh.h has the patch model, the tessellation and
 * the rasterisation), and the render goes through the sampler of IDistort, STMap and LensDistortion (GridWarpRender.h).
 * The viewer overlay edits their points and tangents (GridWarpOverlay.h has its geometry).
 */

#include <algorithm>
#include <cassert>
#include <cfloat> // DBL_MAX
#include <climits> // INT_MAX
#include <cmath>
#include <map>
#include <memory>
#include <numeric>
#include <set>
#include <string>
#include <vector>

#include "ofxsImageEffect.h"
#include "ofxsCoords.h"
#include "ofxsFilter.h"
#include "ofxsMacros.h"
#include "ofxsMaskFromInput.h"
#include "ofxsMaskMix.h"
#include "ofxsMatrix2D.h"
#include "ofxsOverlayDraw.h"
#include "ofxsParamHelpers.h"
#include "ofxsThreadSuite.h"
#include "ofxsTransformInteract.h"
#ifdef OFX_EXTENSIONS_NATRON
#include "ofxNatron.h"
#endif

#include "GridWarpMesh.h"
#include "GridWarpOverlay.h"
#include "GridWarpRender.h"

using namespace OFX;
using GridWarpMesh::Grid;
using GridWarpMesh::GridPoint;
using GridWarpMesh::Lattice;
using GridWarpMesh::Layout;
using GridWarpMesh::Point;
using GridWarpOverlay::Box;
using GridWarpOverlay::BoxHandleEnum;
using GridWarpOverlay::Hit;
using GridWarpOverlay::LineHit;
using GridWarpOverlay::Selection;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "GridWarpOFX"
#define kPluginGrouping "Transform"
#define kPluginDescription \
    "Warp an image with two grids of the same size: the Source is moved from the source grid to the destination " \
    "grid, so that each point of the source grid lands on the matching point of the destination grid.\n" \
    "Each cell of a grid is a bicubic Bézier patch, given by its four corner points and their tangents (each point " \
    "has a north, south, east and west tangent, an offset from the point; the inside of the patch follows from its " \
    "edges with no twist). The render cuts each cell into Submesh Resolution x Submesh Resolution small quads of two " \
    "triangles each, and maps each triangle affinely, as in mesh texture mapping: a higher resolution follows the " \
    "curved patches more closely. The filter is applied at each output pixel's source position, and its kernel is " \
    "stretched where the warp shrinks the image, so that a shrunk area does not alias (except with Impulse).\n" \
    "Outside the destination grid, the output is the Background (Source, transparent black, Destination or the " \
    "Background input); the edge of the grid is not antialiased. Background Mix blends the whole result with the " \
    "background.\n" \
    "Output Morph warps both inputs to a grid in between, Warp of the way from the source grid to the destination grid " \
    "(points and tangents), and dissolves from the warped Source to the warped Destination by Mix. In the transition " \
    "context, the Transition parameter drives both Warp and Mix.\n" \
    "The Mask input (or a channel of the Source, which takes precedence) dissolves the warped image with the unwarped " \
    "Source.\n" \
    "The points of the grids are animatable parameters: each point's position and its four tangents can be keyed, or " \
    "linked, one by one. Their key interpolation is the host's; the plug-in asks for linear interpolation, where the " \
    "host supports it.\n" \
    "In the viewer, each visible grid is drawn in its colour. Click a point to select it, shift-click to add it to the " \
    "selection or remove it, or drag a rectangle from an empty place to select the points inside it (with shift, to add " \
    "them). Drag a selected point to move the whole selection. The selected points show their tangents: drag the end of " \
    "one to bend the curve to the neighbouring point (a tangent of length 0 is shown a few pixels long). Where both " \
    "grids are visible and a point (or a tangent) is at the same place in both, both move together, which does not warp " \
    "the image: hide or lock one grid to move the other alone. Escape cancels a drag, or clears the selection. The image is " \
    "rendered when the pen is released.\n" \
    "Two or more selected points are in a box (Transform Handle): drag its centre to move them, its sides and corners to " \
    "scale them, or the handle above it to turn them.\n" \
    "The keys 4, 6, 8 and 2 of the keypad move the selected points left, right, up and down by one pixel of the image, " \
    "or by 10 pixels with shift, where the host tells these keys from the digits.\n" \
    "With Ripple, each of these edits also changes the other keys of the points by the same amount.\n" \
    "Tool chooses what a click does: with Insert, a click on a line adds a line across it to both grids; " \
    "with Delete, it removes that line from both. With Draw Boundary, a drag replaces both grids by regular ones over a " \
    "rectangle. The Subdivide buttons add a line between every two selected ones.\n" \
    "Scripts set the points through hidden parameters. A grid has " \
    "gridColumns x gridRows points (2 to 24 each). Its point k, k = row x gridColumns + column, counted from the " \
    "bottom-left point (row 0, column 0) along the bottom row first, has its position in source_p " \
    "followed by k (source_p7 for point 7; destination_p7 in the destination grid), in canonical coordinates, and its " \
    "north, south, east and west tangent offsets from the position in source_n7, source_s7, source_e7, source_w7. " \
    "A script that changes gridColumns or gridRows must also set gridLayout to an empty string, and set the points or " \
    "press Resize to Image for both grids.\n" \
    "Where lines were added to an edited grid or removed from it, the points that stay keep their parameters, so that " \
    "their keys and links stay too: gridLayout then holds gridColumns, gridRows and the number that each point has in " \
    "the parameter names, in the order above, separated by spaces. The points are numbered k as above when it is empty, " \
    "or not such a list for this number of columns and rows.\n" \
    "\"Resize to Image\" sets a grid to a regular grid over the Source's format (the destination grid over the " \
    "Destination's, if it is connected). As long as no point is keyed or was moved, both grids are set over the Source's " \
    "format when the Source is connected and when Divisions changes.\n" \
    "On an edited grid, Divisions cuts the existing patches at evenly spaced lines instead, in both grids. A finer grid " \
    "whose cells are the old ones cut in equal parts (5 to 9 points, for example) keeps the shape of every line; with " \
    "other numbers, the lines are approximated. Setting an earlier number again in the same session, or an undo, gives " \
    "its grids back, as long as the new ones were not edited. The new points do not follow the expressions of " \
    "the points around them."
#define kPluginIdentifier "net.sf.openfx.GridWarp"
#define kPluginVersionMajor 1 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

#define kClipSource "Source"
#define kClipDestination "Destination"
#define kClipBackground "Background"
#define kClipMask "Mask"

// The largest grid: kGridMax x kGridMax points per grid (the pools of params are described for that many)
constexpr int kGridMax = 24;
constexpr int kSlotCount = kGridMax * kGridMax; // the slots of a pool: each has the params of one point
constexpr int kGridDefault = 5; // the default grid: 5 x 5 points
constexpr double kPointTolerance = 1e-3; // in pixels, between equal positions: the host may store floats
constexpr double kRippleTolerance = 1e-6; // in pixels: a smaller change is none
constexpr double kTimeTolerance = 1e-6; // in frames, between equal times: Natron's
constexpr int kSubmeshResolutionMax = 200;

// the grids
enum GridEnum
{
    eGridSource = 0,
    eGridDestination,
};

// the param name prefixes of each grid's pools
const char* const kGridPrefix[2] = {"source", "destination"};

#define kParamMaskChannelMask "maskChannelMask"
#define kParamMaskChannelMaskLabel "Mask Channel"
#define kParamMaskChannelMaskHint "The channel of the Mask input that dissolves the warped image with the unwarped Source, where Mask is connected and Mask Channel from Source is None. The render fails if the Mask image lacks that channel (A of an RGB image)."
#define kParamMaskChannelMaskDefault 4 // A: the options are None, R, G, B, A
#define kParamMaskChannelInput "maskChannelInput"
#define kParamMaskChannelInputLabel "Mask Channel from Source"
#define kParamMaskChannelInputHint "If not None, the channel of the Source that dissolves the warped image with the unwarped Source (the Mask input is then not used). The render fails if the Source lacks that channel (A of an RGB image)."

#define kParamSourceGroup "sourceGrid"
#define kParamSourceGroupLabel "Source Grid"
#define kParamDestinationGroup "destinationGrid"
#define kParamDestinationGroupLabel "Destination Grid"
#define kParamPointsGroupLabelSuffix " Points"

#define kParamVisibleSuffix "Visible"
#define kParamVisibleLabel "Visible"
#define kParamVisibleHint "Show this grid in the viewer. A hidden grid can't be edited there."
#define kParamLockedSuffix "Locked"
#define kParamLockedLabel "Locked"
#define kParamLockedHint "Lock this grid against edits in the viewer. Divisions still changes it, and the Insert tool and the Subdivide buttons add their lines to it too, which keeps its shape, if the other grid is not locked."
#define kParamSetKeySuffix "SetKey"
#define kParamSetKeyLabel "Set Key"
#define kParamSetKeyHint "Set a key at the current time on every point of this grid and on its tangents, with their current values. While they are keyed, the grids don't follow a new Source."
#define kParamDeleteKeySuffix "DeleteKey"
#define kParamDeleteKeyLabel "Delete Key"
#define kParamDeleteKeyHint "Delete the keys at the current time of every point of this grid and of its tangents."
#define kParamResizeSuffix "ResizeToImage"
#define kParamResizeLabel "Resize to Image"
#define kParamResizeHint "Set this grid to a regular grid over the format of the Source (this button of the destination grid: over the format of the Destination, if it is connected), with the current number of columns and rows, and tangents of a third of the spacing."

#define kParamOutput "output"
#define kParamOutputLabel "Output"
#define kParamOutputHint "The image to output."
#define kParamOutputOptionSource "Source", "The unwarped Source.", "source"
#define kParamOutputOptionSourceWarped "Source Warped", "The Source warped from the source grid to the destination grid.", "sourceWarped"
#define kParamOutputOptionDestination "Destination", "The unwarped Destination.", "destination"
#define kParamOutputOptionDestinationWarped "Destination Warped", "The Destination warped from the destination grid to the source grid.", "destinationWarped"
#define kParamOutputOptionMorph "Morph", "Both inputs warped to the grid in between (Warp), then dissolved (Mix).", "morph"
enum OutputEnum
{
    eOutputSource = 0,
    eOutputSourceWarped,
    eOutputDestination,
    eOutputDestinationWarped,
    eOutputMorph,
};

#define kParamWarp "warp"
#define kParamWarpLabel "Warp"
#define kParamWarpHint "Output Morph: where the grid of the morph is between the source grid (0) and the destination grid (1), for its points and tangents."
#define kParamMorphMix "mix"
#define kParamMorphMixLabel "Mix"
#define kParamMorphMixHint "Output Morph: the dissolve from the warped Source (0) to the warped Destination (1)."

#define kParamBackground "background"
#define kParamBackgroundLabel "Background"
#define kParamBackgroundHint "The output outside the destination grid, and what Background Mix blends with."
#define kParamBackgroundOptionBlack "On Black", "Transparent black.", "black"
#define kParamBackgroundOptionSource "On Source", "The unwarped Source.", "source"
#define kParamBackgroundOptionDestination "On Destination", "The unwarped Destination.", "destination"
#define kParamBackgroundOptionBackground "On Background", "The Background input.", "background"

#define kParamBackgroundMix "backgroundMix"
#define kParamBackgroundMixLabel "Background Mix"
#define kParamBackgroundMixHint "Blends the whole output, inside the grid too, with the background: 0 is the warped image, 1 the background."

#define kParamBBox "bbox"
#define kParamBBoxLabel "Set BBox To"
#define kParamBBoxHint "The region of definition of the output."
#define kParamBBoxOptionUnion "Union", "The union of the background's region and of the warped grid's bounding box (with On Black, the grid's).", "union"
#define kParamBBoxOptionFormat "Format", "The format of the Source.", "format"
enum BBoxEnum
{
    eBBoxUnion = 0,
    eBBoxFormat,
};

#define kParamTransformGroupSuffix "Transform"
#define kParamTransformGroupLabelSuffix " Transform"
#define kParamTranslateSuffix "Translate"
#define kParamRotateSuffix "Rotate"
#define kParamScaleSuffix "Scale"
#define kParamSkewXSuffix "SkewX"
#define kParamSkewYSuffix "SkewY"
#define kParamSkewOrderSuffix "SkewOrder"
#define kParamCenterSuffix "Center"
#define kParamInvertSuffix "InvertMatrix"
#define kParamInvertLabel "Invert"
#define kParamInvertHint "Use the inverse of this transform (with the extra matrix)."
#define kParamMatrixSuffix "Matrix"
#define kParamMatrixLabel "Extra Matrix"
#define kParamMatrixHint "A 3x3 matrix applied to the grid's points before the transform above, by rows: the first two give x' = m11 x + m12 y + m13 and y' = m21 x + m22 y + m23 (in canonical coordinates), the third the projective part (0 0 1 for an affine matrix). It is the 2D part (the x, y and w rows and columns) of a 4x4 matrix whose translation is in its last column."
#define kParamTransformHintSuffix " The grid is moved by Translate, then Rotate, Skew and Scale about Center, with the extra matrix applied to its points first."
// the transform's own hints (SupportExt's mention viewer handles, which GridWarp's transforms don't have)
#define kParamGridTranslateHint "Translation of the grid along the x and y axes, in pixels."
#define kParamGridRotateHint "Rotation angle of the grid in degrees around the Center."
#define kParamGridScaleHint "Scale factor of the grid along the x and y axes, about the Center."
#define kParamGridSkewXHint "Skew of the grid along the x axis."

#define kParamUseSourceTransform "useSourceTransform"
#define kParamUseSourceTransformLabel "Use Source Transform"
#define kParamUseSourceTransformHint "The destination grid is moved by the source transform too (so the transform moves the whole warp), instead of the destination transform."

#define kParamSubmeshResolution "submeshResolution"
#define kParamSubmeshResolutionLabel "Submesh Resolution"
#define kParamSubmeshResolutionHint "The number of sub-quads along each side of a cell, each cut into two triangles that the render maps affinely: a higher resolution follows the curved patches more closely, and takes longer."

#define kParamSourceColor "sourceColor"
#define kParamSourceColorLabel "Source Color"
#define kParamSourceColorHint "The colour of the source grid in the viewer."
#define kParamDestinationColor "destinationColor"
#define kParamDestinationColorLabel "Destination Color"
#define kParamDestinationColorHint "The colour of the destination grid in the viewer."

#define kParamDivisions "divisions"
#define kParamDivisionsLabel "Divisions"
#define kParamDivisionsHint "The number of points along each side of both grids, locked or not. A change rebuilds both grids over the format of the Source, or, if a point is keyed or was moved, cuts both grids at evenly spaced lines, which keeps the warp: closely, or exactly along the lines if each cell is cut in equal parts (from 5 to 9, for example). The points that stay keep their keys, links and expressions. The new ones are keyed where the points around them are, and between keys that are not linear they can get a key at the current time too. They do not follow expressions. An undo, or an earlier number while the project stays open, gives the grids back as they were under that number, with the lines added or deleted then, unless the new ones were edited since. To cut them evenly at the number shown instead, set another number, edit a point, then set this one."

#define kParamAutoVisible "autoVisible"
#define kParamAutoVisibleLabel "Auto Visible"
#define kParamAutoVisibleHint "When the user changes Output, or checks this box, show the grid that the output image follows, and hide the other one: the source grid for Source and Destination Warped, the destination grid for Destination and Source Warped, both for Morph. The Visible checkboxes can still be changed afterwards."

#define kParamAutoKey "autoKey"
#define kParamAutoKeyLabel "Auto Key"
#define kParamAutoKeyHint "An edit in the viewer sets a key at the current time on the edited points, each with its four tangents. If unchecked, an edit changes only the position or the tangent that was dragged: it sets a key if that one is already animated, and else its value at every time."

#define kParamTool "tool"
#define kParamToolLabel "Tool"
#define kParamToolHint "What a click in the viewer does. The tools that add or remove lines change both grids, as they have the same number of points, at all times, whatever Auto Key is."
#define kParamToolOptionEdit "Edit", "Select and drag the points and their tangents.", "edit"
#define kParamToolOptionInsert "Insert", "Click a line of a visible, unlocked grid to add a line that crosses it there, to both grids, at the same place between the lines around it. The other grid may be locked: the lines keep their shape. The points of the new line are keyed where the points around them are; between keys that are not linear, they can get a key at the current time too. They do not follow expressions: next to a point that has one, they are right at the current time only.", "insert"
#define kParamToolOptionDelete "Delete", "Click a line of a visible grid to remove it from both grids, which must be unlocked. The lines that crossed it lose the bends that it held; if it was inserted and not edited since, they are as they were before it.", "delete"
#define kParamToolOptionBoundary "Draw Boundary", "Drag a rectangle to replace both grids, which must be unlocked, by regular grids over it, of Divisions x Divisions points without keys.", "drawBoundary"
enum ToolEnum
{
    eToolEdit = 0,
    eToolInsert,
    eToolDelete,
    eToolBoundary,
};

#define kParamRipple "ripple"
#define kParamRippleLabel "Ripple"
#define kParamRippleHint "An edit of points or tangents in the viewer also changes the keys that they have at the frames of Ripple Range, by the same amount: a move by 5 pixels at the current frame moves each of these keys by 5 pixels. The current frame changes as it does without Ripple, even outside the range, and the points without keys too. While this is checked, the image has a red outline in the viewer. The tools and buttons that add, remove or replace lines don't depend on it."
#define kParamRippleRange "rippleRange"
#define kParamRippleRangeLabel "Ripple Range"
#define kParamRippleRangeHint "The keys that Ripple changes along with the current frame."
#define kParamRippleRangeOptionAll "All", "All the keys.", "all"
#define kParamRippleRangeOptionFromStart "From Start", "The keys before the current frame.", "fromStart"
#define kParamRippleRangeOptionToEnd "To End", "The keys after the current frame.", "toEnd"
#define kParamRippleRangeOptionRange "Range", "The keys from Ripple From to Ripple To, both included.", "range"
enum RippleRangeEnum
{
    eRippleRangeAll = 0,
    eRippleRangeFromStart,
    eRippleRangeToEnd,
    eRippleRangeRange,
};
#define kParamRippleFrom "rippleFrom"
#define kParamRippleFromLabel "Ripple From"
#define kParamRippleFromHint "The first frame of the range, with Ripple Range set to Range."
#define kParamRippleTo "rippleTo"
#define kParamRippleToLabel "Ripple To"
#define kParamRippleToHint "The last frame of the range, with Ripple Range set to Range."

#define kParamLabelPoints "labelPoints"
#define kParamLabelPointsLabel "Label Points"
#define kParamLabelPointsHint "Write the column and the row of each selected point next to it in the viewer, as in \"3,2\": they are counted from 1, from the bottom left of the grid. The labels of the destination grid are above its points, those of the source grid below, or on the other side at the top and bottom of the image. They are on the right of the points, or on the left at the right edge of the image."

#define kParamTransformHandle "transformHandle"
#define kParamTransformHandleLabel "Transform Handle"
#define kParamTransformHandleHint "With the Edit tool, draw a box around the selected points, if there are two or more. Drag its centre to move them, a handle on its sides or corners to scale them about its centre (with shift, by the same factor along x and y), or the handle above it to turn them. The tangents of the points are scaled and turned with them. To drag a tangent that is under the centre, select its point alone."

#define kParamSubdivideColumns "subdivideColumns"
#define kParamSubdivideColumnsLabel "Subdivide Columns"
#define kParamSubdivideColumnsHint "Add a column to both grids halfway between the selected points' columns, from the first one to the last one, or between all the columns if no point is selected. The lines keep their shape, as with the Insert tool. At least one grid must be unlocked."
#define kParamSubdivideRows "subdivideRows"
#define kParamSubdivideRowsLabel "Subdivide Rows"
#define kParamSubdivideRowsHint "Add a row to both grids halfway between the selected points' rows, from the first one to the last one, or between all the rows if no point is selected. The lines keep their shape, as with the Insert tool. At least one grid must be unlocked."
#define kParamSubdivideBoth "subdivide"
#define kParamSubdivideBothLabel "Subdivide Both"
#define kParamSubdivideBothHint "Subdivide Columns and Subdivide Rows at once."

#define kParamGridColumns "gridColumns"
#define kParamGridRows "gridRows"
#define kParamGridLayout "gridLayout" // GridWarpMesh::layoutToString
// the value of Divisions that the grids were last built for. A project that has edited grids but not this param (one that
// no host saved) has the default here: a Divisions of that number then changes nothing.
#define kParamGridDivisions "gridDivisions"
// the rectangle that the regular grid was last fitted to: a point elsewhere was edited
#define kParamFitBottomLeftSuffix "FitBottomLeft"
#define kParamFitTopRightSuffix "FitTopRight"

// The params of a point of a grid's pool: the position, then the north, south, east and west tangent offsets
enum PointParamEnum
{
    ePointP = 0,
    ePointN,
    ePointS,
    ePointE,
    ePointW,
    ePointParamCount,
};
const char* const kPointParamSuffix[ePointParamCount] = {"_p", "_n", "_s", "_e", "_w"};

std::string
pointParamPrefix(int grid,
                 int param)
{
    return std::string(kGridPrefix[grid]) + kPointParamSuffix[param];
}

std::string
pointParamName(int grid,
               int param,
               int k)
{
    return pointParamPrefix(grid, param) + std::to_string(k);
}

std::string
gridParamName(int grid,
              const char* suffix)
{
    return std::string(kGridPrefix[grid]) + suffix;
}

////////////////////////////////////////////////////////////////////////////////

class GridWarpPlugin
    : public ImageEffect
{
public:
    GridWarpPlugin(OfxImageEffectHandle handle);

    // For the viewer overlay (GridWarpInteract), on the thread of the interact and instanceChanged actions.

    // The two grids at time, as the overlay shows them. The points are read again only if a param of the plug-in has
    // changed, or if reread is true; the rest is read at each call.
    const GridWarpOverlay::Layer* overlayLayers(double time, bool reread = false);
    // The selected points of each grid (2): shared by the views, and never saved
    Selection* overlaySelection() { return _selection; }
    void clearOverlaySelection();
    // Sets the edited position or tangent of each point of edited[g], for each grid g, to its value in grids[g]; with
    // eHandleCount, the position and all the tangents
    // With Ripple, the other keys of the params that change are changed too.
    // Nothing is set if the points are no more those of layout.
    void setOverlayEdit(double time, const Layout& layout, const Grid grids[2], const Selection edited[2], GridWarpOverlay::HandleEnum handle);
    Layout getLayout(double time) const;
    bool labelsPoints() const { return _labelPoints->getValue(); }
    bool showsTransformHandle() const { return _transformHandle->getValue(); }
    // Adds the line that crosses the line of hit there, to both grids
    void insertLine(double time, const LineHit& hit);
    // ... and grid, in the params' coordinates, with that line (an invalid grid if it can't have it)
    static Grid withLine(const Grid& grid, const LineHit& hit);
    // Removes the line of hit from both grids
    void deleteLine(double time, const LineHit& hit);
    // Replaces both grids by regular ones, over the rectangle between the opposite corners a and b on the screen
    void drawBoundary(double time, const OfxPointD& a, const OfxPointD& b);
    bool canDrawBoundary(double time) const;
    // Why a click there can't change a line (empty if it can)
    std::string lineRefusal(double time, const LineHit& hit) const;
    bool isLocked(int grid) const { return _locked[grid]->getValue(); }
    bool ripples() const { return _ripple->getValue(); }
    // the format that the grids are fitted to
    OfxRectD getFormat() const { return Coords::clipFormatCanonical(_srcClip, *this); }
    ToolEnum getTool() const { return ofxsChoiceToEnum(_tool->getValue(), eToolBoundary).value_or(eToolEdit); }
    OfxRGBColourD overlayColour(int grid) const;
    // true if the host draws the selection rectangle, and sends it to the plug-in
    bool hostDrawsSelectionRectangle() const { return _selectionRectangleState != nullptr; }

private:
    // the params of one grid's transform
    struct TransformParams
    {
        Double2DParam* translate = nullptr;
        DoubleParam* rotate = nullptr;
        Double2DParam* scale = nullptr;
        DoubleParam* skewX = nullptr;
        DoubleParam* skewY = nullptr;
        ChoiceParam* skewOrder = nullptr;
        Double2DParam* center = nullptr;
        BooleanParam* invert = nullptr;
        Double3DParam* matrix[3] = {nullptr, nullptr, nullptr};
    };

    // what a render, its RoD and its RoI need: the lattices in pixels at the render scale
    struct Geometry
    {
        OutputEnum output = eOutputSourceWarped;
        Lattice target; // the destination triangles
        Lattice source[2]; // the source lattices of the sampled images (source[1] only in a morph)
        Clip* sampled[2] = {nullptr, nullptr};
        double mix = 0.; // the weight of sampled[1]
    };

    // The params of a slot, in both grids: for each param, the number of its keys, then their times and values, or its
    // value if it has none
    typedef std::vector<double> SlotState;

    // A SlotState that is kept, and counted
    class KeptSlot
    {
    public:
        KeptSlot(SlotState slot, size_t* keptValues)
            : values( std::move(slot) )
            , _keptValues(keptValues)
        {
            *_keptValues += values.size();
        }
        ~KeptSlot() { *_keptValues -= values.size(); }
        KeptSlot(const KeptSlot&) = delete;
        KeptSlot& operator=(const KeptSlot&) = delete;

        const SlotState values;

    private:
        size_t* _keptValues;
    };

    // A key of a param: its time and its value
    struct Key
    {
        double time;
        OfxPointD value;
    };

    // Both grids, at all times
    struct GridsState
    {
        Layout layout;
        std::vector<double> fit; // the corners of the rectangles that the grids were last fitted to
        std::vector< std::shared_ptr<const KeptSlot> > slots; // all of them, used or not; the states share the equal ones
        bool edited = false; // see areGridsEdited()
        bool made = false; // by Divisions, which can make them again from the ones before them
    };

    // A change of Divisions, by the user or by the host's undo or redo
    struct DivisionsChange
    {
        int divisions[2] = {0, 0}; // before and after
        std::shared_ptr<const GridsState> grids[2];
    };

    void render(const RenderArguments &args) OVERRIDE FINAL;
    bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;
    bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;
    void getRegionsOfInterest(const RegionsOfInterestArguments &args, RegionOfInterestSetter &rois) OVERRIDE FINAL;
    void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;
    void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;
    void changedClip(const InstanceChangedArgs &args, const std::string &clipName) OVERRIDE FINAL;

    bool isTransition() const { return getContext() == eContextTransition; }
    OutputEnum getOutput(double time) const;
    void getWarpMix(double time, double* warp, double* mix) const;
    Grid getGrid(int grid, double time) const;
    Matrix3x3 getGridTransform(int grid, double time) const;
    // the transform that moves the grid: its own, or the source's (Use Source Transform)
    Matrix3x3 getMovingTransform(int grid, double time) const;
    // the grid in canonical coordinates, moved by its transform
    Grid getTransformedGrid(int grid, double time) const;
    void getGeometry(double time, const OfxPointD& renderScale, Geometry* geo) const;
    int getSubmeshResolution(double time) const;
    bool processesAllChannels(double time) const;
    Image* fetchCheckedImage(Clip* clip, const RenderArguments& args, BitDepthEnum depth, PixelComponentEnum components);
    GridWarpBackgroundEnum getBackground(double time) const;
    Clip* backgroundClip(GridWarpBackgroundEnum background) const;
    void setGrid(int grid, const Grid& g, double time, bool setKeys = false);
    bool setLayout(const Layout& layout, double time);
    std::vector<int> freeSlots(const Layout& used, size_t count) const;
    void resampleGrids(const std::vector<double>& u, const std::vector<double>& v, double time);
    SlotState getSlot(int slot, double time) const;
    void setSlot(int slot, const SlotState& state, double time);
    std::shared_ptr<const GridsState> getGridsState(double time, const std::shared_ptr<const GridsState>& similar, bool made);
    static bool sameGrids(const GridsState& a, const GridsState& b);
    bool restoreDivisions(int n, const GridsState& now, double time, std::shared_ptr<const GridsState>* base);
    void rememberDivisions(DivisionsChange change);
    void divisionsChanged(double time);
    void subdivide(bool columns, bool rows, double time);
    Grid regularGrid(const OfxRectD& rect, double time) const;
    void resizeGridToImage(int grid, Clip* clip, double time);
    void deleteKeys(int grid, double time);
    std::vector<Key> rippledKeys(const Double2DParam& param, double time) const;
    void enableRippleRange();
    void showOutputGrids(double time);
    void selectionRectangleChanged(double time);
    bool isGridPointParam(const std::string& paramName) const;
    bool isGridEdited(int grid, double time) const;
    bool areGridsEdited(double time) const;
    MultiPlane::InputChannel maskChannel(double time, Clip** clip) const;

    Clip* _dstClip = nullptr;
    Clip* _srcClip = nullptr;
    Clip* _dstInClip = nullptr; // the Destination input (SourceTo in the transition context)
    Clip* _bgClip = nullptr;
    Clip* _maskClip = nullptr;
    BooleanParam* _processR = nullptr;
    BooleanParam* _processG = nullptr;
    BooleanParam* _processB = nullptr;
    BooleanParam* _processA = nullptr;
    ChoiceParam* _maskChannelMask = nullptr;
    ChoiceParam* _maskChannelInput = nullptr;
    BooleanParam* _maskApply = nullptr; // nullptr if the host has no Apply Mask
    BooleanParam* _maskInvert = nullptr;
    BooleanParam* _maskFringe = nullptr;
    Double2DParam* _points[2][ePointParamCount][kSlotCount] = {};
    ChoiceParam* _output = nullptr; // nullptr in the transition context
    DoubleParam* _warp = nullptr;
    DoubleParam* _mix = nullptr;
    DoubleParam* _transition = nullptr; // the transition context's Transition
    ChoiceParam* _background = nullptr;
    DoubleParam* _backgroundMix = nullptr;
    ChoiceParam* _bbox = nullptr;
    TransformParams _transform[2];
    BooleanParam* _useSourceTransform = nullptr;
    IntParam* _submeshResolution = nullptr;
    ChoiceParam* _filter = nullptr;
    BooleanParam* _clamp = nullptr;
    BooleanParam* _deringing = nullptr;
    BooleanParam* _blackOutside = nullptr;
    IntParam* _divisions = nullptr;
    IntParam* _gridColumns = nullptr;
    IntParam* _gridRows = nullptr;
    StringParam* _gridLayout = nullptr;
    IntParam* _gridDivisions = nullptr;
    size_t _keptValues = 0; // in the slots of _divisionsChanges
    std::vector<DivisionsChange> _divisionsChanges; // the oldest first
    Double2DParam* _fitBottomLeft[2] = {nullptr, nullptr};
    Double2DParam* _fitTopRight[2] = {nullptr, nullptr};
    // the overlay
    BooleanParam* _visible[2] = {nullptr, nullptr};
    BooleanParam* _locked[2] = {nullptr, nullptr};
    RGBParam* _colour[2] = {nullptr, nullptr};
    BooleanParam* _autoVisible = nullptr; // nullptr in the transition context
    BooleanParam* _autoKey = nullptr;
    BooleanParam* _ripple = nullptr;
    ChoiceParam* _rippleRange = nullptr;
    IntParam* _rippleFrom = nullptr;
    IntParam* _rippleTo = nullptr;
    ChoiceParam* _tool = nullptr;
    BooleanParam* _labelPoints = nullptr;
    BooleanParam* _transformHandle = nullptr;
    IntParam* _selectionRectangleState = nullptr; // Natron only
    GridWarpOverlay::Layer _layers[2];
    double _layersTime = 0.;
    bool _layersCurrent[2] = {false, false}; // _layers[g].grid is the grid at _layersTime
    Selection _selection[2];
    Selection _selectionBase[2]; // the selection when the host's rectangle started
    int _selectionRectangleLastState = 0;
};

GridWarpPlugin::GridWarpPlugin(OfxImageEffectHandle handle)
    : ImageEffect(handle)
{
    _dstClip = fetchClip(kOfxImageEffectOutputClipName);
    _srcClip = fetchClip(isTransition() ? kOfxImageEffectTransitionSourceFromClipName : kClipSource);
    _dstInClip = fetchClip(isTransition() ? kOfxImageEffectTransitionSourceToClipName : kClipDestination);
    _bgClip = isTransition() ? nullptr : fetchClip(kClipBackground);
    _maskClip = isTransition() ? nullptr : fetchClip(kClipMask);
    _processR = fetchBooleanParam(kNatronOfxParamProcessR);
    _processG = fetchBooleanParam(kNatronOfxParamProcessG);
    _processB = fetchBooleanParam(kNatronOfxParamProcessB);
    _processA = fetchBooleanParam(kNatronOfxParamProcessA);
    if (_maskClip) {
        _maskChannelMask = fetchChoiceParam(kParamMaskChannelMask);
        _maskChannelInput = fetchChoiceParam(kParamMaskChannelInput);
        _maskApply = paramExists(kParamMaskApply) ? fetchBooleanParam(kParamMaskApply) : nullptr;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        _maskFringe = fetchBooleanParam(kParamMaskFringe);
    }
    for (int g = 0; g < 2; ++g) {
        for (int p = 0; p < ePointParamCount; ++p) {
            for (int k = 0; k < kSlotCount; ++k) {
                _points[g][p][k] = fetchDouble2DParam( pointParamName(g, p, k) );
            }
        }
        TransformParams& t = _transform[g];
        t.translate = fetchDouble2DParam( gridParamName(g, kParamTranslateSuffix) );
        t.rotate = fetchDoubleParam( gridParamName(g, kParamRotateSuffix) );
        t.scale = fetchDouble2DParam( gridParamName(g, kParamScaleSuffix) );
        t.skewX = fetchDoubleParam( gridParamName(g, kParamSkewXSuffix) );
        t.skewY = fetchDoubleParam( gridParamName(g, kParamSkewYSuffix) );
        t.skewOrder = fetchChoiceParam( gridParamName(g, kParamSkewOrderSuffix) );
        t.center = fetchDouble2DParam( gridParamName(g, kParamCenterSuffix) );
        t.invert = fetchBooleanParam( gridParamName(g, kParamInvertSuffix) );
        for (int r = 0; r < 3; ++r) {
            t.matrix[r] = fetchDouble3DParam( gridParamName(g, kParamMatrixSuffix) + std::to_string(r + 1) );
        }
    }
    if ( isTransition() ) {
        _transition = fetchDoubleParam(kOfxImageEffectTransitionParamName);
    } else {
        _output = fetchChoiceParam(kParamOutput);
        _warp = fetchDoubleParam(kParamWarp);
        _mix = fetchDoubleParam(kParamMorphMix);
    }
    _background = fetchChoiceParam(kParamBackground);
    _backgroundMix = fetchDoubleParam(kParamBackgroundMix);
    _bbox = fetchChoiceParam(kParamBBox);
    _useSourceTransform = fetchBooleanParam(kParamUseSourceTransform);
    _submeshResolution = fetchIntParam(kParamSubmeshResolution);
    _filter = fetchChoiceParam(kParamFilterType);
    _clamp = fetchBooleanParam(kParamFilterClamp);
    _deringing = fetchBooleanParam(kParamFilterDeringing);
    _blackOutside = fetchBooleanParam(kParamFilterBlackOutside);
    _divisions = fetchIntParam(kParamDivisions);
    _gridColumns = fetchIntParam(kParamGridColumns);
    _gridRows = fetchIntParam(kParamGridRows);
    _gridLayout = fetchStringParam(kParamGridLayout);
    _gridDivisions = fetchIntParam(kParamGridDivisions);
    for (int g = 0; g < 2; ++g) {
        _fitBottomLeft[g] = fetchDouble2DParam( gridParamName(g, kParamFitBottomLeftSuffix) );
        _fitTopRight[g] = fetchDouble2DParam( gridParamName(g, kParamFitTopRightSuffix) );
        _visible[g] = fetchBooleanParam( gridParamName(g, kParamVisibleSuffix) );
        _locked[g] = fetchBooleanParam( gridParamName(g, kParamLockedSuffix) );
        _colour[g] = fetchRGBParam( (g == eGridSource) ? kParamSourceColor : kParamDestinationColor );
    }
    _autoVisible = isTransition() ? nullptr : fetchBooleanParam(kParamAutoVisible);
    _autoKey = fetchBooleanParam(kParamAutoKey);
    _ripple = fetchBooleanParam(kParamRipple);
    _rippleRange = fetchChoiceParam(kParamRippleRange);
    _rippleFrom = fetchIntParam(kParamRippleFrom);
    _rippleTo = fetchIntParam(kParamRippleTo);
    _tool = fetchChoiceParam(kParamTool);
    _labelPoints = fetchBooleanParam(kParamLabelPoints);
    _transformHandle = fetchBooleanParam(kParamTransformHandle);
#ifdef OFX_EXTENSIONS_NATRON
    if ( paramExists(kNatronOfxParamSelectionRectangleState) ) {
        _selectionRectangleState = fetchIntParam(kNatronOfxParamSelectionRectangleState);
    }
#endif

    enableRippleRange();

    // last (setValue may send instanceChanged): on hosts that ignore normalised defaults, the default grids and
    // centres to canonical coordinates
    for (int g = 0; g < 2; ++g) {
        for (int k = 0; k < kSlotCount; ++k) {
            ofxsDenormaliseUntouchedDefault(*this, *_points[g][ePointP][k], /*isPosition=*/ true);
            for (int p = ePointN; p < ePointParamCount; ++p) {
                ofxsDenormaliseUntouchedDefault(*this, *_points[g][p][k], /*isPosition=*/ false);
            }
        }
        ofxsDenormaliseUntouchedDefault(*this, *_transform[g].center, /*isPosition=*/ true);
        ofxsDenormaliseUntouchedDefault(*this, *_fitBottomLeft[g], /*isPosition=*/ true);
        ofxsDenormaliseUntouchedDefault(*this, *_fitTopRight[g], /*isPosition=*/ true);
    }
}

OutputEnum
GridWarpPlugin::getOutput(double time) const
{
    if (!_output) {
        return eOutputMorph; // the transition context
    }

    return ofxsChoiceToEnum(_output->getValueAtTime(time), eOutputMorph).value_or(eOutputSourceWarped);
}

void
GridWarpPlugin::getWarpMix(double time,
                           double* warp,
                           double* mix) const
{
    if (_transition) {
        *warp = *mix = _transition->getValueAtTime(time);
    } else {
        *warp = _warp->getValueAtTime(time);
        // the hard range, on hosts that don't enforce it
        *mix = (std::max)( 0., (std::min)( 1., _mix->getValueAtTime(time) ) );
    }
}

Grid
GridWarpPlugin::getGrid(int grid,
                        double time) const
{
    const Layout layout = getLayout(time);
    Grid g;
    g.cols = layout.cols;
    g.rows = layout.rows;
    g.pts.resize( layout.slots.size() );
    for (size_t k = 0; k < g.pts.size(); ++k) {
        GridPoint& gp = g.pts[k];
        Point* dst[ePointParamCount] = {&gp.p, &gp.n, &gp.s, &gp.e, &gp.w};
        for (int p = 0; p < ePointParamCount; ++p) {
            _points[grid][p][layout.slots[k]]->getValueAtTime(time, dst[p]->x, dst[p]->y);
        }
    }

    return g;
}

Matrix3x3
GridWarpPlugin::getGridTransform(int grid,
                             double time) const
{
    const TransformParams& t = _transform[grid];
    OfxPointD translate, scaleParam, center;
    t.translate->getValueAtTime(time, translate.x, translate.y);
    t.scale->getValueAtTime(time, scaleParam.x, scaleParam.y);
    t.center->getValueAtTime(time, center.x, center.y);
    OfxPointD scale;
    ofxsTransformGetScale(scaleParam, /*scaleUniform=*/ false, &scale);
    const double rads = ofxsToRadians( t.rotate->getValueAtTime(time) );
    const bool skewOrderYX = (t.skewOrder->getValueAtTime(time) != 0);
    // T.C.R.K.S.C^-1, then the extra matrix first
    const Matrix3x3 transform = ofxsMatTransformCanonical( translate.x, translate.y, scale.x, scale.y,
                                                           t.skewX->getValueAtTime(time), t.skewY->getValueAtTime(time),
                                                           skewOrderYX, rads, center.x, center.y );
    double m[3][3];
    for (int r = 0; r < 3; ++r) {
        t.matrix[r]->getValueAtTime(time, m[r][0], m[r][1], m[r][2]);
    }
    const Matrix3x3 extra(m[0][0], m[0][1], m[0][2], m[1][0], m[1][1], m[1][2], m[2][0], m[2][1], m[2][2]);
    Matrix3x3 full = transform * extra;
    if ( t.invert->getValueAtTime(time) ) {
        Matrix3x3 inverse;
        if ( full.inverse(&inverse) ) {
            full = inverse;
        }
    }

    return full;
}

Matrix3x3
GridWarpPlugin::getMovingTransform(int grid,
                                    double time) const
{
    const int transformGrid = ( (grid == eGridDestination) && _useSourceTransform->getValueAtTime(time) ) ? eGridSource : grid;

    return getGridTransform(transformGrid, time);
}

Grid
GridWarpPlugin::getTransformedGrid(int grid,
                                   double time) const
{
    return GridWarpMesh::transformed( getGrid(grid, time), getMovingTransform(grid, time) );
}

// Submesh Resolution, within its range on hosts that don't enforce it (a larger one would overflow the lattice's indices)
int
GridWarpPlugin::getSubmeshResolution(double time) const
{
    return (std::max)( 1, (std::min)(_submeshResolution->getValueAtTime(time), kSubmeshResolutionMax) );
}

bool
GridWarpPlugin::processesAllChannels(double time) const
{
    return _processR->getValueAtTime(time) && _processG->getValueAtTime(time) && _processB->getValueAtTime(time) &&
           _processA->getValueAtTime(time);
}

void
GridWarpPlugin::getGeometry(double time,
                            const OfxPointD& renderScale,
                            Geometry* geo) const
{
    geo->output = getOutput(time);
    // the same lattices in the render (draft included), the RoD and the RoI
    const int resolution = getSubmeshResolution(time);
    // canonical to pixels at the render scale
    const double par = Coords::parOrOne( _dstClip->getPixelAspectRatio() );
    const Matrix3x3 toPixel(renderScale.x / par, 0., 0., 0., renderScale.y, 0., 0., 0., 1.);
    const Grid s = GridWarpMesh::transformed(getTransformedGrid(eGridSource, time), toPixel);
    const Grid d = GridWarpMesh::transformed(getTransformedGrid(eGridDestination, time), toPixel);
    switch (geo->output) {
    case eOutputSource:
    case eOutputDestination:
        break; // no warp
    case eOutputSourceWarped:
        geo->target = GridWarpMesh::tessellate(d, resolution);
        geo->source[0] = GridWarpMesh::tessellate(s, resolution);
        geo->sampled[0] = _srcClip;
        break;
    case eOutputDestinationWarped:
        geo->target = GridWarpMesh::tessellate(s, resolution);
        geo->source[0] = GridWarpMesh::tessellate(d, resolution);
        geo->sampled[0] = _dstInClip;
        break;
    case eOutputMorph: {
        double warp, mix;
        getWarpMix(time, &warp, &mix);
        geo->target = GridWarpMesh::tessellate(GridWarpMesh::lerp(s, d, warp), resolution);
        geo->source[0] = GridWarpMesh::tessellate(s, resolution);
        geo->source[1] = GridWarpMesh::tessellate(d, resolution);
        geo->sampled[0] = _srcClip;
        geo->sampled[1] = _dstInClip;
        geo->mix = mix;
        break;
    }
    }
}

GridWarpBackgroundEnum
GridWarpPlugin::getBackground(double time) const
{
    return ofxsChoiceToEnum( _background->getValueAtTime(time), eGridWarpBackgroundBackground ).value_or(eGridWarpBackgroundSource);
}

Clip*
GridWarpPlugin::backgroundClip(GridWarpBackgroundEnum background) const
{
    switch (background) {
    case eGridWarpBackgroundBlack:
        return nullptr;
    case eGridWarpBackgroundSource:
        return _srcClip;
    case eGridWarpBackgroundDestination:
        return _dstInClip;
    case eGridWarpBackgroundBackground:
        return _bgClip;
    }

    return nullptr;
}

MultiPlane::InputChannel
GridWarpPlugin::maskChannel(double time,
                            Clip** clip) const
{
    if (!_maskClip) {
        return MultiPlane::InputChannel(); // no mask (the transition context)
    }
    const MultiPlane::InputChannel fromSource = MultiPlane::getInputChannel(*_maskChannelInput, time, MultiPlane::InputChannelMenu::eFixed, _srcClip);
    if (fromSource.kind != MultiPlane::InputChannel::eKindNone) {
        *clip = _srcClip;

        return fromSource;
    }
    *clip = _maskClip;
    if ( ( _maskApply && !_maskApply->getValueAtTime(time) ) || !_maskClip->isConnected() ) {
        return MultiPlane::InputChannel(); // no mask
    }

    return MultiPlane::getInputChannel(*_maskChannelMask, time, MultiPlane::InputChannelMenu::eFixed, _maskClip);
}

// the image of clip at the render's time, checked against the output's depth and components, and against the render
// scale and field (nullptr if disconnected)
Image*
GridWarpPlugin::fetchCheckedImage(Clip* clip,
                                  const RenderArguments& args,
                                  BitDepthEnum depth,
                                  PixelComponentEnum components)
{
    if ( !clip || !clip->isConnected() ) {
        return nullptr;
    }
    auto_ptr<Image> img( clip->fetchImage(args.time) );
    if ( img.get() ) {
        checkBadRenderScaleOrField(img, args);
        if ( (img->getPixelDepth() != depth) || (img->getPixelComponents() != components) ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }

    return img.release();
}

void
GridWarpPlugin::render(const RenderArguments &args)
{
    const double time = args.time;
    auto_ptr<Image> dst( _dstClip->fetchImage(time) );
    if ( !dst.get() ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    const BitDepthEnum depth = dst->getPixelDepth();
    const PixelComponentEnum components = dst->getPixelComponents();
    {
        const char* error = !ofxsChoiceToEnum( _background->getValueAtTime(time), eGridWarpBackgroundBackground ) ? "Unknown background" :
                            ( _output && !ofxsChoiceToEnum(_output->getValueAtTime(time), eOutputMorph) ) ? "Unknown output" :
                            nullptr;
        ofxsRenderFailsUnless(*this, error == nullptr, error);
    }
    checkBadRenderScaleOrField(dst, args);
    GridWarpRenderArgs r;
    r.dstImg = dst.get();
    r.renderWindow = args.renderWindow;
    r.renderScale = args.renderScale;
    Geometry geo;
    getGeometry(time, args.renderScale, &geo);
    if ( abort() ) {
        return;
    }
    auto_ptr<const Image> src( fetchCheckedImage(_srcClip, args, depth, components) );
    auto_ptr<const Image> dstIn( fetchCheckedImage(_dstInClip, args, depth, components) );
    GridWarpMesh::PixelMap map;
    r.map = &map;
    if ( (geo.output == eOutputSource) || (geo.output == eOutputDestination) ) {
        // the unwarped input itself, as isIdentity gives it (no mask, Clamp or unprocessed channel): an empty map,
        // which is all background
        GridWarpMesh::rasterise(Lattice(), nullptr, nullptr, args.renderWindow, &map);
        r.background = (geo.output == eOutputSource) ? src.get() : dstIn.get();
        r.srcImg = r.background;
        gridWarpRender(*this, r);

        return;
    }
    const GridWarpBackgroundEnum background = getBackground(time);
    GridWarpMesh::rasterise(geo.target, &geo.source[0], geo.sampled[1] ? &geo.source[1] : nullptr, args.renderWindow, &map);
    if ( abort() ) {
        return;
    }
    r.backgroundMix = (std::max)( 0., (std::min)( 1., _backgroundMix->getValueAtTime(time) ) );
    auto_ptr<const Image> bgIn( (background == eGridWarpBackgroundBackground) ? fetchCheckedImage(_bgClip, args, depth, components) : nullptr );
    r.background = (background == eGridWarpBackgroundSource) ? src.get() :
                   (background == eGridWarpBackgroundDestination) ? dstIn.get() :
                   (background == eGridWarpBackgroundBackground) ? bgIn.get() : nullptr;
    for (int i = 0; i < 2; ++i) {
        Clip* c = geo.sampled[i];
        r.sampled[i] = (c == _srcClip) ? src.get() : (c == _dstInClip) ? dstIn.get() : nullptr;
        if ( c && c->isConnected() ) {
            // bounds the stretched kernels, as in Distortion.cpp (and in getRegionsOfInterest)
            r.sourceSize[i] = gridWarpSourceSize( c->getRegionOfDefinition(time), args.renderScale,
                                                  Coords::parOrOne( c->getPixelAspectRatio() ) );
        }
    }
    // a morph (a disconnected input is transparent black there)
    r.morph = (geo.sampled[1] != nullptr);
    r.morphMix = geo.mix;
    r.srcImg = src.get();
    // the mask (Source's channel first): where it is applied, a missing image is 0
    Clip* maskClip = nullptr;
    const MultiPlane::InputChannel maskCh = maskChannel(time, &maskClip);
    auto_ptr<const Image> maskOwned;
    if (maskCh.kind == MultiPlane::InputChannel::eKindMissing) {
        ofxsRenderFailsUnless(*this, false, "The mask channel is not in its input");
    } else if (maskCh.kind == MultiPlane::InputChannel::eKindChannel) {
        r.doMasking = true;
        if (maskClip == _srcClip) {
            r.maskImg = src.get();
        } else if ( maskClip && maskClip->isConnected() ) {
            maskOwned.reset( maskClip->fetchImage(time) );
            r.maskImg = maskOwned.get();
        }
        if (r.maskImg) {
            if (maskClip != _srcClip) {
                checkBadRenderScaleOrField(r.maskImg, args);
            }
            const int index = MultiPlane::getColorChannelComponentIndex(r.maskImg->getPixelComponents(), maskCh.index);
            ofxsRenderFailsUnless(*this, index >= 0, "The mask channel is not in its input");
            r.maskComponent = index;
            if (r.maskImg->getPixelDepth() != depth) {
                throwSuiteStatusException(kOfxStatErrImageFormat);
            }
        }
        r.maskInvert = _maskInvert->getValueAtTime(time);
        r.maskFringe = _maskFringe->getValueAtTime(time);
    }
    r.processR = _processR->getValueAtTime(time);
    r.processG = _processG->getValueAtTime(time);
    r.processB = _processB->getValueAtTime(time);
    r.processA = _processA->getValueAtTime(time);
    // draft: Impulse (the lattices stay those of the RoI)
    FilterEnum filter = args.renderQualityDraft ? eFilterImpulse : eFilterCubic;
    if (!args.renderQualityDraft) {
        const int value = _filter->getValueAtTime(time);
        ofxsRenderFailsUnless(*this, ofxsFilterIsValid(value), "Unknown filter");
        filter = static_cast<FilterEnum>(value);
    }
    r.filter = filter;
    // the new plug-ins' Clamp (eFilterClampNegative): Clamp sets the negative output to 0, Deringing is the range clamp
    r.clipNegative = _clamp->getValueAtTime(time);
    r.rangeClamp = _deringing->getValueAtTime(time);
    r.blackOutside = _blackOutside->getValueAtTime(time);
    gridWarpRender(*this, r);
} // GridWarpPlugin::render

bool
GridWarpPlugin::isIdentity(const IsIdentityArguments &args,
                           Clip * &identityClip,
                           double & /*identityTime*/,
                           int& /*view*/,
                           std::string& /*plane*/)
{
    const double time = args.time;
    const OutputEnum output = getOutput(time);
    bool unwarped = (output == eOutputSource);
    if ( (output == eOutputSourceWarped) && (getBackground(time) == eGridWarpBackgroundSource) && !_clamp->getValueAtTime(time) ) {
        // equal grids (after their transforms) give the Source back (the background is the Source too)
        const Grid s = getTransformedGrid(eGridSource, time);
        const Grid d = getTransformedGrid(eGridDestination, time);
        bool equal = true;
        for (size_t k = 0; equal && k < s.pts.size(); ++k) {
            const GridPoint& a = s.pts[k];
            const GridPoint& b = d.pts[k];
            const Point* pa[ePointParamCount] = {&a.p, &a.n, &a.s, &a.e, &a.w};
            const Point* pb[ePointParamCount] = {&b.p, &b.n, &b.s, &b.e, &b.w};
            for (int p = 0; p < ePointParamCount; ++p) {
                equal = equal && (pa[p]->x == pb[p]->x) && (pa[p]->y == pb[p]->y);
            }
        }
        // with Black Outside off, the render repeats the Source's edge pixels inside the grid where it reaches past
        // the Source's RoD: the identity only where it does not
        if ( equal && !_blackOutside->getValueAtTime(time) && _srcClip->isConnected() ) {
            const OfxPointD rsOne = {1., 1.};
            Geometry geo;
            getGeometry(time, rsOne, &geo);
            const double par = Coords::parOrOne( _dstClip->getPixelAspectRatio() );
            const OfxRectD grid = GridWarpMesh::latticeBounds(geo.target);
            const OfxRectD srcRod = _srcClip->getRegionOfDefinition(time);
            // in pixels, within the rounding of the conversions (a grid over the format of a Source of that RoD)
            const double eps = 1e-6;
            equal = Coords::rectIsEmpty(grid) ||
                    ( (srcRod.x1 / par <= grid.x1 + eps) && (grid.x2 - eps <= srcRod.x2 / par) &&
                      (srcRod.y1 <= grid.y1 + eps) && (grid.y2 - eps <= srcRod.y2) );
        }
        unwarped = equal;
    }
    if (unwarped) {
        identityClip = _srcClip;

        return true;
    }
    if ( (output == eOutputDestination) && _dstInClip->isConnected() ) {
        identityClip = _dstInClip;

        return true;
    }

    return false;
}

// the union of a and b (an empty rectangle is ignored)
static OfxRectD
rectUnion(const OfxRectD& a,
          const OfxRectD& b)
{
    OfxRectD r;
    Coords::rectBoundingBox(a, b, &r);

    return r;
}

// r clamped to the infinite RoD's bounds (a huge or infinite warped grid)
static OfxRectD
clampToInfinite(const OfxRectD& r)
{
    const double lo = kOfxFlagInfiniteMin, hi = kOfxFlagInfiniteMax;

    return { (std::max)( lo, (std::min)(r.x1, hi) ), (std::max)( lo, (std::min)(r.y1, hi) ),
             (std::max)( lo, (std::min)(r.x2, hi) ), (std::max)( lo, (std::min)(r.y2, hi) ) };
}

bool
GridWarpPlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                      OfxRectD &rod)
{
    const double time = args.time;
    const OfxPointD rsOne = {1., 1.};
    Geometry geo;
    getGeometry(time, rsOne, &geo);
    if (geo.output == eOutputSource) {
        rod = _srcClip->getRegionOfDefinition(time);

        return true;
    }
    if (geo.output == eOutputDestination) {
        rod = _dstInClip->isConnected() ? _dstInClip->getRegionOfDefinition(time) : OfxRectD{0., 0., 0., 0.};

        return true;
    }
    const double par = Coords::parOrOne( _dstClip->getPixelAspectRatio() );
    if (ofxsChoiceToEnum(_bbox->getValueAtTime(time), eBBoxFormat).value_or(eBBoxUnion) == eBBoxFormat) {
        rod = Coords::clipFormatCanonical(_srcClip, *this);

        return true;
    }
    // the warped grid's bounding box (its finite vertices), plus one pixel on each side (the filter at its
    // point-sampled edge)
    OfxRectD grid = GridWarpMesh::latticeBounds(geo.target);
    if ( !Coords::rectIsEmpty(grid) ) {
        grid.x1 = (grid.x1 - 1.) * par;
        grid.x2 = (grid.x2 + 1.) * par;
        grid.y1 -= 1.;
        grid.y2 += 1.;
        grid = clampToInfinite(grid);
    }
    const GridWarpBackgroundEnum background = getBackground(time);
    Clip* bg = backgroundClip(background);
    OfxRectD bgRod = {0., 0., 0., 0.};
    if ( bg && bg->isConnected() ) {
        bgRod = bg->getRegionOfDefinition(time);
    }
    rod = rectUnion(grid, bgRod);
    // the mask dissolves with the unwarped Source, and the unprocessed channels are the Source's
    if ( _srcClip->isConnected() ) {
        Clip* maskClip = nullptr;
        if ( !processesAllChannels(time) || (maskChannel(time, &maskClip).kind == MultiPlane::InputChannel::eKindChannel) ) {
            rod = rectUnion( rod, _srcClip->getRegionOfDefinition(time) );
        }
    }

    return true;
}

void
GridWarpPlugin::getRegionsOfInterest(const RegionsOfInterestArguments &args,
                                     RegionOfInterestSetter &rois)
{
    const double time = args.time;
    const double par = Coords::parOrOne( _dstClip->getPixelAspectRatio() );
    Geometry geo;
    getGeometry(time, args.renderScale, &geo);
    // the render window, in pixels at the render scale
    OfxRectI window;
    Coords::toPixelEnclosing(args.regionOfInterest, args.renderScale, par, &window);
    // the unwarped images are read in the render window (background, mask, unprocessed channels)
    OfxRectD roi[2] = { args.regionOfInterest, args.regionOfInterest }; // Source, Destination
    // the filter's radius (the render's filter, or a wider one in draft, which renders with Impulse)
    const FilterEnum filter = ofxsChoiceToEnum(_filter->getValueAtTime(time), eFilterSinc4).value_or(eFilterCubic);
    const double radius = (std::max)( 1., static_cast<double>( ofxsFilterRadius(filter) ) );
    for (int i = 0; i < 2; ++i) {
        Clip* c = geo.sampled[i];
        if ( !c || !c->isConnected() ) {
            continue;
        }
        const OfxRectD rod = c->getRegionOfDefinition(time);
        // the widest kernel of the render (gridWarpMaxKernelWidth)
        const double maxWidth = gridWarpMaxKernelWidth( gridWarpSourceSize( rod, args.renderScale, Coords::parOrOne( c->getPixelAspectRatio() ) ) );
        // the source triangles of the destination triangles that may cover a pixel center of the window, and the
        // kernel widths of the render there: the row norms of each triangle's affine map (separableKernelWidth)
        OfxRectD box = {1., 1., 0., 0.};
        bool any = false;
        bool whole = false; // a source vertex at infinity, or NaN: the input's whole RoD
        double wx = 1., wy = 1.;
        const Lattice& t = geo.target;
        const Lattice& s = geo.source[i];
        auto addTriangle = [&](int i0, int i1, int i2) {
            const GridWarpMesh::Point* d[3] = {&t.v[i0], &t.v[i1], &t.v[i2]};
            const GridWarpMesh::Point* p[3] = {&s.v[i0], &s.v[i1], &s.v[i2]};
            GridWarpMesh::Affine m;
            if ( !GridWarpMesh::triangleAffine(*d[0], *d[1], *d[2], *p[0], *p[1], *p[2], &m) ) {
                return; // degenerate: it covers nothing (rasterise)
            }
            const double x1 = (std::min)( d[0]->x, (std::min)(d[1]->x, d[2]->x) );
            const double x2 = (std::max)( d[0]->x, (std::max)(d[1]->x, d[2]->x) );
            const double y1 = (std::min)( d[0]->y, (std::min)(d[1]->y, d[2]->y) );
            const double y2 = (std::max)( d[0]->y, (std::max)(d[1]->y, d[2]->y) );
            if ( (x2 < window.x1) || (x1 > window.x2) || (y2 < window.y1) || (y1 > window.y2) ) {
                return;
            }
            const double hx = std::hypot(m.a, m.b), hy = std::hypot(m.d, m.e);
            bool finite = std::isfinite(hx) && std::isfinite(hy);
            for (const GridWarpMesh::Point* q : p) {
                finite = finite && std::isfinite(q->x) && std::isfinite(q->y);
            }
            if (!finite) {
                whole = true;

                return;
            }
            wx = (std::max)(wx, hx);
            wy = (std::max)(wy, hy);
            for (const GridWarpMesh::Point* q : p) {
                if (!any) {
                    box = {q->x, q->y, q->x, q->y};
                    any = true;
                } else {
                    box = { (std::min)(box.x1, q->x), (std::min)(box.y1, q->y), (std::max)(box.x2, q->x), (std::max)(box.y2, q->y) };
                }
            }
        };
        for (int J = 0; J + 1 < t.ny; ++J) {
            for (int I = 0; I + 1 < t.nx; ++I) {
                const int v00 = J * t.nx + I, v10 = v00 + 1, v01 = v00 + t.nx, v11 = v01 + 1;
                addTriangle(v00, v10, v11);
                addTriangle(v00, v11, v01);
            }
        }
        const int which = (c == _srcClip) ? 0 : 1;
        if (whole) {
            roi[which] = rectUnion(roi[which], rod);
        }
        if (!any) {
            continue;
        }
        // the reach of the stretched kernel, plus the filter's taps around the position
        const double mx = radius * (std::min)(wx, maxWidth) + 2., my = radius * (std::min)(wy, maxWidth) + 2.;
        // pixels at the render scale to canonical
        const OfxRectD canonical = clampToInfinite( { (box.x1 - mx) * par / args.renderScale.x, (box.y1 - my) / args.renderScale.y,
                                                      (box.x2 + mx) * par / args.renderScale.x, (box.y2 + my) / args.renderScale.y } );
        roi[which] = rectUnion(roi[which], canonical);
        if ( !_blackOutside->getValueAtTime(time) && (rod.x1 < rod.x2) && (rod.y1 < rod.y2) ) {
            // the edge pixels repeat: also the part of the input nearest to the positions outside it
            const OfxRectD nearest = { (std::min)( (std::max)(canonical.x1, rod.x1), rod.x2 ), (std::min)( (std::max)(canonical.y1, rod.y1), rod.y2 ),
                                       (std::min)( (std::max)(canonical.x2, rod.x1), rod.x2 ), (std::min)( (std::max)(canonical.y2, rod.y1), rod.y2 ) };
            const double cx = mx * par / args.renderScale.x, cy = my / args.renderScale.y;
            roi[which] = rectUnion( roi[which], clampToInfinite( {nearest.x1 - cx, nearest.y1 - cy, nearest.x2 + cx, nearest.y2 + cy} ) );
        }
    }
    rois.setRegionOfInterest(*_srcClip, roi[0]);
    if ( _dstInClip->isConnected() ) {
        rois.setRegionOfInterest(*_dstInClip, roi[1]);
    }
}

void
GridWarpPlugin::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
    // every image input has the output's components and depth, so that the render reads them alike (the mask
    // keeps its own components: it is read by channel)
    const PixelComponentEnum components = _srcClip->isConnected() ? _srcClip->getPixelComponents() : ePixelComponentRGBA;
    clipPreferences.setClipComponents(*_dstClip, components);
    clipPreferences.setClipComponents(*_dstInClip, components);
    if (_bgClip) {
        clipPreferences.setClipComponents(*_bgClip, components);
    }
}

void
GridWarpPlugin::setGrid(int grid,
                        const Grid& g,
                        double time,
                        bool setKeys)
{
    const Layout layout = getLayout(time);
    assert( g.pts.size() == layout.slots.size() );
    for (size_t k = 0; k < g.pts.size(); ++k) {
        const GridPoint& gp = g.pts[k];
        const Point* src[ePointParamCount] = {&gp.p, &gp.n, &gp.s, &gp.e, &gp.w};
        for (int p = 0; p < ePointParamCount; ++p) {
            Double2DParam* param = _points[grid][p][layout.slots[k]];
            if ( setKeys || (param->getNumKeys() > 0) ) {
                param->setValueAtTime(time, src[p]->x, src[p]->y);
            } else {
                param->setValue(src[p]->x, src[p]->y);
            }
        }
    }
}

// a regular grid over rect, with the current numbers of points
Grid
GridWarpPlugin::regularGrid(const OfxRectD& rect,
                            double time) const
{
    const Layout layout = getLayout(time);

    return GridWarpMesh::defaultGrid(rect, layout.cols, layout.rows);
}

// a regular grid over the format of clip (of the project, if it is not connected)
void
GridWarpPlugin::resizeGridToImage(int grid,
                                  Clip* clip,
                                  double time)
{
    const OfxRectD rect = Coords::clipFormatCanonical(clip, *this);

    setGrid(grid, regularGrid(rect, time), time);
    _fitBottomLeft[grid]->setValue(rect.x1, rect.y1);
    _fitTopRight[grid]->setValue(rect.x2, rect.y2);
}

// Is a point of the grid keyed, or elsewhere than where the grid was last fitted? This is read from the points when it
// is needed, not recorded when they change: a host reports as user edits the changes of its undo, one by one (a param
// whose keys are not all removed yet), and params that didn't change (Natron's Restore Defaults).
bool
GridWarpPlugin::isGridEdited(int grid,
                             double time) const
{
    const OfxPointD p1 = _fitBottomLeft[grid]->getValue();
    const OfxPointD p2 = _fitTopRight[grid]->getValue();
    const Layout layout = getLayout(time);
    const Grid fitted = GridWarpMesh::defaultGrid({p1.x, p1.y, p2.x, p2.y}, layout.cols, layout.rows);

    for (size_t k = 0; k < fitted.pts.size(); ++k) {
        const GridPoint& gp = fitted.pts[k];
        const Point* values[ePointParamCount] = {&gp.p, &gp.n, &gp.s, &gp.e, &gp.w};
        for (int p = 0; p < ePointParamCount; ++p) {
            const Double2DParam* param = _points[grid][p][layout.slots[k]];
            const OfxPointD v = param->getValueAtTime(time);
            if ( (param->getNumKeys() > 0) ||
                 !( (std::fabs(v.x - values[p]->x) <= kPointTolerance) && (std::fabs(v.y - values[p]->y) <= kPointTolerance) ) ) {
                return true;
            }
        }
    }

    return false;
}

// ... or do the two grids have other lines than those of a number of Divisions?
bool
GridWarpPlugin::areGridsEdited(double time) const
{
    const Layout layout = getLayout(time);

    return !layout.inOrder() || (layout.cols != layout.rows) || isGridEdited(eGridSource, time) || isGridEdited(eGridDestination, time);
}

// The slots of the points: a slot is the number of a point in the names of its params. The points that stay keep theirs
// when lines are added or removed, and so their keys, their links and their expressions; the slots of a removed line keep
// their values and keys, unused.
Layout
GridWarpPlugin::getLayout(double time) const
{
    const int cols = (std::max)( 2, (std::min)(_gridColumns->getValueAtTime(time), kGridMax) );
    const int rows = (std::max)( 2, (std::min)(_gridRows->getValueAtTime(time), kGridMax) );

    return GridWarpMesh::layoutFromString(_gridLayout->getValueAtTime(time), cols, rows, kSlotCount);
}

// false, and nothing changes, if the params don't take it: a param linked to another node's keeps its value. The points
// must not be set then, as they are not those of this layout.
bool
GridWarpPlugin::setLayout(const Layout& layout,
                          double time)
{
    const Layout old = getLayout(time);
    if (old == layout) {
        return true;
    }
    for (const Layout* l : {&layout, &old}) {
        _gridColumns->setValue(l->cols);
        _gridRows->setValue(l->rows);
        _gridLayout->setValue( GridWarpMesh::layoutToString(*l) );
        if ( (l == &layout) && (getLayout(time) == layout) ) {
            return true;
        }
    }

    return false;
}

// count slots for new points. An undo may still need the values of a removed point, and more so its keys: first the
// slots that hold nothing, then the other unused ones without keys, then those with keys, and then the used ones.
std::vector<int>
GridWarpPlugin::freeSlots(const Layout& used,
                          size_t count) const
{
    std::vector<bool> isUsed(kSlotCount, false);
    for (int slot : used.slots) {
        isUsed[slot] = true;
    }
    std::vector<int> bins[4];
    for (int slot = 0; slot < kSlotCount; ++slot) {
        int bin = isUsed[slot] ? 3 : 0;
        for (int g = 0; g < 2 && !isUsed[slot]; ++g) {
            for (int p = 0; p < ePointParamCount; ++p) {
                const Double2DParam& param = *_points[g][p][slot];
                const OfxPointD v = param.getValue();
                bin = (std::max)( bin, (param.getNumKeys() > 0) ? 2 : ( (v.x != 0.) || (v.y != 0.) ) ? 1 : 0 );
            }
        }
        bins[bin].push_back(slot);
    }
    std::vector<int> slots;
    for (const std::vector<int>& bin : bins) {
        slots.insert( slots.end(), bin.begin(), bin.end() );
    }
    slots.resize( (std::min)(slots.size(), count) );

    return slots;
}

// The times of the keys of param
static std::vector<double>
keyTimes(const Double2DParam& param)
{
    std::vector<double> times( param.getNumKeys() );
    for (size_t i = 0; i < times.size(); ++i) {
        times[i] = param.getKeyTime( static_cast<int>(i) );
    }

    return times;
}

// Multiplies the value of param by scale(t) at each of its keys t, or by scale(time) if it has none
template <class F>
static void
scaleParam(Double2DParam* param,
           double time,
           const F& scale)
{
    const std::vector<double> times = keyTimes(*param);
    if ( times.empty() ) {
        const OfxPointD v = param->getValueAtTime(time);
        const double k = scale(time);
        if ( (k != 1.) && ( (v.x != 0.) || (v.y != 0.) ) ) {
            param->setValue(v.x * k, v.y * k);
        }
    }
    for (double t : times) {
        const OfxPointD v = param->getValueAtTime(t);
        const double k = scale(t);
        if (k != 1.) {
            param->setValueAtTime(t, v.x * k, v.y * k);
        }
    }
}

// Cuts both grids at the lines u and v (GridWarpMesh::resampled), at all times. The points that stay keep their slots:
// only their tangents next to a new line change, by the same factor at each of their keys. A new point is keyed where
// one of the points around it is, and gets a plain value if none is. Between two such keys, its value is exact if the
// host interpolates linearly. If it isn't at the current time (an old point has an expression, or another
// interpolation), the new point gets a key there too. The selected points that stay are still selected.
void
GridWarpPlugin::resampleGrids(const std::vector<double>& u,
                              const std::vector<double>& v,
                              double time)
{
    const Layout old = getLayout(time);
    Layout layout;
    layout.cols = static_cast<int>( u.size() );
    layout.rows = static_cast<int>( v.size() );
    const auto isOld = [&](int i, int j) { return u[i] == std::floor(u[i]) && v[j] == std::floor(v[j]); };
    const auto oldPoint = [&](int i, int j) { return static_cast<size_t>(v[j]) * old.cols + static_cast<size_t>(u[i]); };
    // the slots
    Layout kept = old; // the slots that stay
    kept.slots.clear();
    for (int j = 0; j < layout.rows; ++j) {
        for (int i = 0; i < layout.cols; ++i) {
            if ( isOld(i, j) ) {
                kept.slots.push_back(old.slots[oldPoint(i, j)]);
            }
        }
    }
    const size_t count = u.size() * v.size();
    std::vector<int> slots;
    if ( old.slots.size() + count - kept.slots.size() <= static_cast<size_t>(kSlotCount) ) {
        slots = freeSlots( old, count - kept.slots.size() ); // the slots of the removed points keep their values
    } else {
        slots = freeSlots( kept, count - kept.slots.size() );
    }
    size_t next = 0;
    Selection selection[2] = {_selection[0], _selection[1]};
    for (Selection& s : selection) {
        s.resize(old.slots.size(), false);
        const Selection from = s;
        s.assign(count, false);
        for (size_t k = 0; k < count; ++k) {
            const int i = static_cast<int>(k) % layout.cols, j = static_cast<int>(k) / layout.cols;
            s[k] = isOld(i, j) && from[oldPoint(i, j)];
        }
    }
    for (int j = 0; j < layout.rows; ++j) {
        for (int i = 0; i < layout.cols; ++i) {
            if ( isOld(i, j) ) {
                layout.slots.push_back(old.slots[oldPoint(i, j)]);
            } else {
                layout.slots.push_back(slots[next++]);
            }
        }
    }
    // all is computed before any param changes: a new point may take the slot of a removed one
    std::map<double, Grid> newGrids[2]; // at the times of the keys, and at time
    std::vector< std::set<double> > keysOfNew[2]; // by point
    for (int g = 0; g < 2; ++g) {
        std::map<double, Grid>& grids = newGrids[g];
        const auto addGrid = [&](double t) {
            if ( grids.find(t) == grids.end() ) {
                grids.emplace( t, GridWarpMesh::resampled(getGrid(g, t), u, v) );
            }
        };
        std::vector< std::set<double> > oldTimes( old.slots.size() );
        for (size_t k = 0; k < old.slots.size(); ++k) {
            for (int p = 0; p < ePointParamCount; ++p) {
                const std::vector<double> times = keyTimes(*_points[g][p][old.slots[k]]);
                oldTimes[k].insert( times.begin(), times.end() );
            }
        }
        std::vector< std::set<double> >& newTimes = keysOfNew[g];
        newTimes.resize(count);
        for (int j = 0; j < layout.rows; ++j) {
            for (int i = 0; i < layout.cols; ++i) {
                if ( isOld(i, j) ) {
                    continue;
                }
                std::set<double>& times = newTimes[static_cast<size_t>(j) * layout.cols + i];
                for (double row : {std::floor(v[j]), std::ceil(v[j])}) {
                    for (double col : {std::floor(u[i]), std::ceil(u[i])}) {
                        const std::set<double>& t = oldTimes[static_cast<size_t>(row) * old.cols + static_cast<size_t>(col)];
                        times.insert( t.begin(), t.end() );
                    }
                }
                for (double t : times) {
                    addGrid(t);
                }
            }
        }
        addGrid(time);
    }
    if ( !setLayout(layout, time) ) {
        return;
    }
    for (int g = 0; g < 2; ++g) {
        for (int j = 0; j < layout.rows; ++j) {
            for (int i = 0; i < layout.cols; ++i) {
                const size_t k = static_cast<size_t>(j) * layout.cols + i;
                const double scale[ePointParamCount] = {
                    1., GridWarpMesh::lineSpacing(v, j, true), GridWarpMesh::lineSpacing(v, j, false),
                    GridWarpMesh::lineSpacing(u, i, true), GridWarpMesh::lineSpacing(u, i, false)
                };
                for (int p = 0; p < ePointParamCount; ++p) {
                    Double2DParam* param = _points[g][p][layout.slots[k]];
                    if ( isOld(i, j) ) {
                        scaleParam(param, time, [k = scale[p]](double) { return k; });
                        continue;
                    }
                    if (param->getNumKeys() > 0) {
                        param->deleteAllKeys();
                    }
                    const auto value = [&](double t) {
                        const GridPoint& gp = newGrids[g].at(t).pts[k];
                        const Point* values[ePointParamCount] = {&gp.p, &gp.n, &gp.s, &gp.e, &gp.w};

                        return *values[p];
                    };
                    const Point now = value(time);
                    if ( keysOfNew[g][k].empty() ) {
                        param->setValue(now.x, now.y);
                        continue;
                    }
                    for (double t : keysOfNew[g][k]) {
                        param->setValueAtTime(t, value(t).x, value(t).y);
                    }
                    const OfxPointD keyed = param->getValueAtTime(time);
                    if ( !( (std::fabs(keyed.x - now.x) <= kPointTolerance) && (std::fabs(keyed.y - now.y) <= kPointTolerance) ) ) {
                        param->setValueAtTime(time, now.x, now.y);
                    }
                }
            }
        }
    }
    for (int g = 0; g < 2; ++g) {
        _selection[g] = selection[g];
    }
    _layersCurrent[0] = _layersCurrent[1] = false;
}

// The lines 0 to count - 1, and u
static std::vector<double>
linesWith(int count,
          double u)
{
    std::vector<double> lines(1, u);
    for (int i = 0; i < count; ++i) {
        lines.push_back(i);
    }
    std::sort( lines.begin(), lines.end() );

    return lines;
}

static std::vector<double>
allLines(int count)
{
    std::vector<double> lines(count);
    std::iota(lines.begin(), lines.end(), 0.);

    return lines;
}

Grid
GridWarpPlugin::withLine(const Grid& grid,
                         const LineHit& hit)
{
    const int count = hit.row ? grid.cols : grid.rows;
    if ( (count >= kGridMax) || (hit.u >= count - 1) ) { // full, or smaller than when the line was hit
        return Grid();
    }

    return GridWarpMesh::resampled( grid, hit.row ? linesWith(grid.cols, hit.u) : allLines(grid.cols),
                                    hit.row ? allLines(grid.rows) : linesWith(grid.rows, hit.u) );
}

static std::string
fullGridMessage()
{
    return "A grid has at most " + std::to_string(kGridMax) + " columns and " + std::to_string(kGridMax) + " rows.";
}

std::string
GridWarpPlugin::lineRefusal(double time,
                            const LineHit& hit) const
{
    const Layout layout = getLayout(time);
    if (getTool() == eToolDelete) {
        if ( isLocked(eGridSource) || isLocked(eGridDestination) ) {
            return "Unlock both grids to delete a line: it is removed from both.";
        }

        return ( (hit.row ? layout.rows : layout.cols) > 2 ) ? "" : "A grid has at least 2 columns and 2 rows.";
    }
    if ( isLocked(hit.grid) ) {
        return "This grid is locked.";
    }

    return ( (hit.row ? layout.cols : layout.rows) < kGridMax ) ? "" : fullGridMessage();
}

void
GridWarpPlugin::insertLine(double time,
                           const LineHit& hit)
{
    const Layout layout = getLayout(time);
    EditBlock eb(*this, "Insert GridWarp line", EditBlock::eBeginNow, EditBlock::eHostErrorsIgnore);
    resampleGrids( hit.row ? linesWith(layout.cols, hit.u) : allLines(layout.cols),
                   hit.row ? allLines(layout.rows) : linesWith(layout.rows, hit.u), time );
}

void
GridWarpPlugin::subdivide(bool columns,
                          bool rows,
                          double time)
{
    if ( _locked[0]->getValue() && _locked[1]->getValue() ) {
        sendMessage(Message::eMessageError, "", "Both grids are locked.");

        return;
    }
    const Layout layout = getLayout(time);
    // the selected columns and rows, from the first to the last of each
    int first[2] = {layout.cols, layout.rows}, last[2] = {-1, -1};
    for (const Selection& selection : _selection) {
        for (size_t k = 0; k < selection.size() && k < layout.slots.size(); ++k) {
            if (selection[k]) {
                const int at[2] = {static_cast<int>(k) % layout.cols, static_cast<int>(k) / layout.cols};
                for (int d = 0; d < 2; ++d) {
                    first[d] = (std::min)(first[d], at[d]);
                    last[d] = (std::max)(last[d], at[d]);
                }
            }
        }
    }
    const int counts[2] = {layout.cols, layout.rows};
    const bool wanted[2] = {columns, rows};
    std::vector<double> lines[2];
    for (int d = 0; d < 2; ++d) {
        if (last[d] < 0) { // nothing is selected: the whole grid
            first[d] = 0;
            last[d] = counts[d] - 1;
        }
        for (int i = 0; i < counts[d]; ++i) {
            lines[d].push_back(i);
            if ( wanted[d] && (first[d] <= i) && (i < last[d]) ) {
                lines[d].push_back(i + 0.5);
            }
        }
        if ( lines[d].size() > static_cast<size_t>(kGridMax) ) {
            sendMessage( Message::eMessageError, "", fullGridMessage() );

            return;
        }
    }
    if (lines[0].size() + lines[1].size() > static_cast<size_t>(layout.cols + layout.rows)) {
        EditBlock eb(*this, "Subdivide GridWarp grids", EditBlock::eBeginNow, EditBlock::eHostErrorsIgnore);
        resampleGrids(lines[0], lines[1], time);
    }
}

// The slots of the line keep their values and keys. On both sides of it, the tangents that faced it are lengthened, at
// each of their keys, by the factors of GridWarpMesh::joinScales() at that time: so each curve that an inserted line cut
// becomes the curve that it was. A tangent without keys takes the factor at the first key of the points around it, so that
// the result is the same from any frame.
void
GridWarpPlugin::deleteLine(double time,
                           const LineHit& hit)
{
    const Layout old = getLayout(time);
    // the points of the line are at first + i * step, and the lines before and after it at across from them
    const int first = hit.row ? hit.line * old.cols : hit.line;
    const int step = hit.row ? 1 : old.cols, across = hit.row ? old.cols : 1;
    const int count = hit.row ? old.cols : old.rows;
    const int last = (hit.row ? old.rows : old.cols) - 1;
    const bool inside = (hit.line > 0) && (hit.line < last);
    std::map<double, Grid> grids[2]; // at the times of the keys, before any change
    double times[2] = {time, time}; // for the tangents without keys
    for (int g = 0; inside && g < 2; ++g) {
        for (int i = 0; i < count; ++i) {
            const int k = first + i * step;
            for (int around : {k - across, k, k + across}) {
                for (int p = 0; p < ePointParamCount; ++p) {
                    for ( double t : keyTimes(*_points[g][p][old.slots[around]]) ) {
                        if ( grids[g].find(t) == grids[g].end() ) {
                            grids[g][t] = getGrid(g, t);
                        }
                    }
                }
            }
        }
        if ( grids[g].empty() ) {
            grids[g][time] = getGrid(g, time);
        }
        times[g] = grids[g].begin()->first;
    }
    Layout layout;
    layout.cols = old.cols - (hit.row ? 0 : 1);
    layout.rows = old.rows - (hit.row ? 1 : 0);
    Selection selection[2];
    for (int k = 0; k < static_cast<int>( old.slots.size() ); ++k) {
        if ( (hit.row ? k / old.cols : k % old.cols) == hit.line ) {
            continue;
        }
        layout.slots.push_back(old.slots[k]);
        for (int g = 0; g < 2; ++g) {
            selection[g].push_back( k < static_cast<int>( _selection[g].size() ) && _selection[g][k] );
        }
    }
    EditBlock eb(*this, "Delete GridWarp line", EditBlock::eBeginNow, EditBlock::eHostErrorsIgnore);
    if ( !setLayout(layout, time) ) {
        return;
    }
    const PointParamEnum forward = hit.row ? ePointN : ePointE, backward = hit.row ? ePointS : ePointW;
    for (int g = 0; inside && g < 2; ++g) {
        for (int i = 0; i < count; ++i) {
            const int k = first + i * step;
            const auto lengthen = [&](int point, PointParamEnum p, int end) {
                scaleParam(_points[g][p][old.slots[point]], times[g], [&](double t) {
                    const Grid& grid = grids[g].at(t);
                    double scale[2];
                    GridWarpMesh::joinScales(grid.pts[k - across], grid.pts[k], grid.pts[k + across], /*row=*/ !hit.row, scale);

                    return scale[end];
                });
            };
            lengthen(k - across, forward, 0);
            lengthen(k + across, backward, 1);
            // the tangents out of the grid follow the inner ones, as when a line is added (GridWarpMesh::lineSpacing)
            if (hit.line == 1) {
                lengthen(k - across, backward, 0);
            }
            if (hit.line + 1 == last) {
                lengthen(k + across, forward, 1);
            }
        }
    }
    for (int g = 0; g < 2; ++g) {
        _selection[g] = selection[g];
    }
    _layersCurrent[0] = _layersCurrent[1] = false;
}

bool
GridWarpPlugin::canDrawBoundary(double time) const
{
    for (int g = 0; g < 2; ++g) {
        Matrix3x3 inverse;
        if ( isLocked(g) || !getMovingTransform(g, time).inverse(&inverse) ) {
            return false;
        }
    }

    return _visible[0]->getValue() || _visible[1]->getValue();
}

void
GridWarpPlugin::drawBoundary(double time,
                             const OfxPointD& a,
                             const OfxPointD& b)
{
    if ( !canDrawBoundary(time) ) {
        return;
    }
    const int n = (std::max)( 2, (std::min)(_divisions->getValue(), kGridMax) );
    const OfxRectD rect = {(std::min)(a.x, b.x), (std::min)(a.y, b.y), (std::max)(a.x, b.x), (std::max)(a.y, b.y)};
    EditBlock eb(*this, "Draw GridWarp boundary", EditBlock::eBeginNow, EditBlock::eHostErrorsIgnore);
    Layout layout;
    layout.cols = layout.rows = n;
    layout.slots = freeSlots( getLayout(time), static_cast<size_t>(n) * n );
    if ( !setLayout(layout, time) ) {
        return;
    }
    _gridDivisions->setValue(n);
    for (int g = 0; g < 2; ++g) {
        for (int slot : layout.slots) {
            for (int p = 0; p < ePointParamCount; ++p) {
                if (_points[g][p][slot]->getNumKeys() > 0) {
                    _points[g][p][slot]->deleteAllKeys();
                }
            }
        }
    }
    for (int g = 0; g < 2; ++g) {
        Matrix3x3 fromDisplay;
        (void)getMovingTransform(g, time).inverse(&fromDisplay);
        setGrid(g, GridWarpMesh::transformed(GridWarpMesh::defaultGrid(rect, n, n), fromDisplay), time);
        _selection[g].assign(layout.slots.size(), false);
    }
    _layersCurrent[0] = _layersCurrent[1] = false;
}

GridWarpPlugin::SlotState
GridWarpPlugin::getSlot(int slot,
                        double time) const
{
    SlotState state;
    for (int g = 0; g < 2; ++g) {
        for (int p = 0; p < ePointParamCount; ++p) {
            const Double2DParam& param = *_points[g][p][slot];
            const std::vector<double> times = keyTimes(param);
            state.push_back( static_cast<double>( times.size() ) );
            for (double t : times) {
                const OfxPointD v = param.getValueAtTime(t);
                state.insert( state.end(), {t, v.x, v.y} );
            }
            if ( times.empty() ) {
                const OfxPointD v = param.getValueAtTime(time);
                state.insert( state.end(), {v.x, v.y} );
            }
        }
    }

    return state;
}

// Sets only the params that differ
void
GridWarpPlugin::setSlot(int slot,
                        const SlotState& state,
                        double time)
{
    const SlotState current = getSlot(slot, time);
    size_t i = 0, c = 0; // where the param starts in each
    for (int g = 0; g < 2; ++g) {
        for (int p = 0; p < ePointParamCount; ++p) {
            Double2DParam* param = _points[g][p][slot];
            const int keys = static_cast<int>(state[i]), currentKeys = static_cast<int>(current[c]);
            const size_t size = 1 + ( (keys > 0) ? 3 * static_cast<size_t>(keys) : 2 );
            const size_t currentSize = 1 + ( (currentKeys > 0) ? 3 * static_cast<size_t>(currentKeys) : 2 );
            if ( (keys != currentKeys) || !std::equal(state.begin() + i, state.begin() + i + size, current.begin() + c) ) {
                bool sameTimes = (keys == currentKeys);
                for (int k = 0; sameTimes && k < keys; ++k) {
                    sameTimes = (state[i + 1 + 3 * k] == current[c + 1 + 3 * k]);
                }
                if ( (currentKeys > 0) && !sameTimes ) {
                    param->deleteAllKeys();
                }
                for (int k = 0; k < keys; ++k) {
                    const double* key = &state[i + 1 + 3 * static_cast<size_t>(k)];
                    param->setValueAtTime(key[0], key[1], key[2]);
                }
                if (keys == 0) {
                    param->setValue(state[i + 1], state[i + 2]);
                }
            }
            i += size;
            c += currentSize;
        }
    }
}

// The grids now. The slots that are as in similar (nullptr if there is none) are shared with it, and so is the whole
// state if nothing differs. made: whether Divisions made the grids, if they are not known yet.
std::shared_ptr<const GridWarpPlugin::GridsState>
GridWarpPlugin::getGridsState(double time,
                              const std::shared_ptr<const GridsState>& similar,
                              bool made)
{
    const std::shared_ptr<GridsState> state = std::make_shared<GridsState>();
    state->layout = getLayout(time);
    for (int g = 0; g < 2; ++g) {
        for (const Double2DParam* corner : {_fitBottomLeft[g], _fitTopRight[g]}) {
            const OfxPointD v = corner->getValue();
            state->fit.insert( state->fit.end(), {v.x, v.y} );
        }
    }
    bool same = similar && (similar->layout == state->layout) && (similar->fit == state->fit);
    for (int slot = 0; slot < kSlotCount; ++slot) {
        SlotState s = getSlot(slot, time);
        const bool shared = similar && (similar->slots[slot]->values == s);
        same = same && shared;
        state->slots.push_back( shared ? similar->slots[slot] : std::make_shared<const KeptSlot>(std::move(s), &_keptValues) );
    }
    if (same) {
        return similar;
    }
    state->edited = areGridsEdited(time);
    state->made = made;
    for (auto change = _divisionsChanges.rbegin(); change != _divisionsChanges.rend(); ++change) {
        for (int side = 1; side >= 0; --side) {
            if ( sameGrids(*change->grids[side], *state) ) {
                state->made = change->grids[side]->made;

                return state;
            }
        }
    }

    return state;
}

// The same points, whatever the unused slots hold
bool
GridWarpPlugin::sameGrids(const GridsState& a,
                          const GridsState& b)
{
    return &a == &b || ( a.layout == b.layout && std::all_of( a.layout.slots.begin(), a.layout.slots.end(), [&](int slot) {
        return a.slots[slot] == b.slots[slot] || a.slots[slot]->values == b.slots[slot]->values;
    } ) );
}

// Divisions goes back to n (or forward again): follows the way that the grids came, back in time, through one of the
// remembered changes or several, and puts the last grids of n on it back. A host may merge several changes into one undo step
// (Natron, for a slider, the arrow keys and the wheel), which then goes from the last number to the first one at once. The
// undo and redo of the host are on this way too, so it leads to the grids of the next redo as well.
//
// All the slots that these changes wrote are put back. The unused ones among them may be those of a line that was removed
// before the changes, which the next undo needs.
//
// A slot that isn't as the changes left it was taken since, by a line that was then removed: it is not written, as an undo
// may need it. If the grids need it, *base is set to them, and the caller sets them as a new change. If there are no grids
// of n, *base is set to those that n is cut from: the last ones on the way that Divisions didn't make, not a resampling of
// them, so that trying several numbers loses nothing.
//
// Grids that were not edited are over the format of the Source, which may have changed since. One that was over another
// rectangle than the grids that Divisions made from it (the format of the Destination) keeps it, so that an undo stays
// exact.
bool
GridWarpPlugin::restoreDivisions(int n,
                                 const GridsState& now,
                                 double time,
                                 std::shared_ptr<const GridsState>* base)
{
    std::shared_ptr<const GridsState> from; // now, as the last change knows it
    const GridsState* at = &now;
    bool made = true; // all the grids so far on the way
    auto change = _divisionsChanges.rbegin();
    for (; change != _divisionsChanges.rend(); ++change) {
        if ( sameGrids(*change->grids[1], *at) ) {
            from = from ? from : change->grids[1];
            made = made && at->made;
            if (made) {
                *base = change->grids[0];
            }
            at = change->grids[0].get();
            if (change->divisions[0] == n) {
                break;
            }
        }
    }
    if ( change == _divisionsChanges.rend() ) {
        return false;
    }
    const std::shared_ptr<const GridsState> to = change->grids[0];
    const auto same = [&now](const GridsState& state, int slot) { return now.slots[slot]->values == state.slots[slot]->values; };
    if ( !std::all_of( to->layout.slots.begin(), to->layout.slots.end(), [&](int slot) { return same(*from, slot) || same(*to, slot); } ) ) {
        *base = to;

        return false;
    }
    if ( setLayout(to->layout, time) ) {
        for (int slot = 0; slot < kSlotCount; ++slot) {
            if ( (from->slots[slot] != to->slots[slot]) && same(*from, slot) ) {
                setSlot(slot, to->slots[slot]->values, time);
            }
        }
        for (int g = 0; g < 2; ++g) {
            _fitBottomLeft[g]->setValue(to->fit[4 * g], to->fit[4 * g + 1]);
            _fitTopRight[g]->setValue(to->fit[4 * g + 2], to->fit[4 * g + 3]);
        }
        const OfxRectD format = Coords::clipFormatCanonical(_srcClip, *this);
        const double current[4] = {format.x1, format.y1, format.x2, format.y2};
        const bool edited = areGridsEdited(time);
        for (int g = 0; g < 2; ++g) {
            const auto fit = to->fit.begin() + 4 * g;
            if ( !edited && ( to->made || std::equal(fit, fit + 4, change->grids[1]->fit.begin() + 4 * g) ) && !std::equal(fit, fit + 4, current) ) {
                resizeGridToImage(g, _srcClip, time);
            }
        }
    }
    *base = to;

    return true;
}

// Keeps the last changes, as many as fit in 128 MB, and one at least. Past that, the grids that Divisions made between two
// changes go first, the oldest before the others: the two changes become one, and Divisions can make these grids again.
// Then the oldest change goes: its number resamples the grids, as it does after the project was saved and loaded.
void
GridWarpPlugin::rememberDivisions(DivisionsChange change)
{
    constexpr size_t kMaxValues = 16 * 1024 * 1024;
    constexpr size_t kValuesOfChange = 4 * kSlotCount; // the size of its pointers to the slots, in values

    std::vector<DivisionsChange>& changes = _divisionsChanges;
    changes.push_back( std::move(change) );
    while ( (changes.size() > 1) && (_keptValues + changes.size() * kValuesOfChange > kMaxValues) ) {
        const auto next = std::adjacent_find( changes.begin(), changes.end(), [](const DivisionsChange& a, const DivisionsChange& b) {
            return a.grids[1]->made && sameGrids(*a.grids[1], *b.grids[0]);
        } );
        if ( next == changes.end() ) {
            changes.erase( changes.begin() );
            continue;
        }
        next[1].divisions[0] = next[0].divisions[0];
        next[1].grids[0] = next[0].grids[0];
        changes.erase(next);
    }
}

// The user, or the host's undo or redo, changed Divisions: the grids that go with it.
//
// The host doesn't record what the plug-in sets here (an edit block would be a new undo step, in the middle of an undo):
// it expects the same values from the same change (Natron). Resampling an edited grid loses its shape, and the new
// points may take the slots of removed ones. So the plug-in keeps what it replaced, and puts it back when Divisions goes
// back.
void
GridWarpPlugin::divisionsChanged(double time)
{
    const int before = _gridDivisions->getValue();
    const int n = (std::max)( 2, (std::min)(_divisions->getValue(), kGridMax) );
    if ( (before == n) && areGridsEdited(time) ) {
        return; // the host has set the grids itself, with Divisions (Natron's undo of Restore Defaults)
    }
    _gridDivisions->setValue(n);
    DivisionsChange change;
    change.divisions[0] = before;
    change.divisions[1] = n;
    change.grids[0] = getGridsState(time, _divisionsChanges.empty() ? nullptr : _divisionsChanges.back().grids[1], false);
    std::shared_ptr<const GridsState> base = change.grids[0];
    if ( (before == n) || !restoreDivisions(n, *change.grids[0], time, &base) ) {
        if ( !base->edited && ( (before == n) || (base->layout.cols != n) ) ) {
            const Layout regular = GridWarpMesh::layoutFromString(std::string(), n, n, kSlotCount);
            if ( !setLayout(regular, time) ) {
                return;
            }
            for (int slot : regular.slots) {
                for (int g = 0; g < 2; ++g) {
                    for (int p = 0; p < ePointParamCount; ++p) {
                        if (_points[g][p][slot]->getNumKeys() > 0) {
                            _points[g][p][slot]->deleteAllKeys(); // left by a line that was removed
                        }
                    }
                }
            }
            resizeGridToImage(eGridSource, _srcClip, time);
            resizeGridToImage(eGridDestination, _srcClip, time);
        } else {
            if ( !setLayout(base->layout, time) ) {
                return;
            }
            for (int slot : base->layout.slots) {
                setSlot(slot, base->slots[slot]->values, time);
            }
            if ( (base->layout.cols != n) || (base->layout.rows != n) ) {
                const auto lines = [n](int count) {
                    std::vector<double> u(n);
                    for (int i = 0; i < n; ++i) {
                        u[i] = i * (count - 1) / static_cast<double>(n - 1); // exact at the lines that stay
                    }

                    return u;
                };
                resampleGrids(lines(base->layout.cols), lines(base->layout.rows), time);
            }
        }
        base = change.grids[0];
    }
    clearOverlaySelection(); // the points have other places
    _layersCurrent[0] = _layersCurrent[1] = false;
    if (before != n) {
        change.grids[1] = getGridsState(time, base, true);
        rememberDivisions( std::move(change) );
    }
}

void
GridWarpPlugin::deleteKeys(int grid,
                           double time)
{
    const Layout layout = getLayout(time);
    const Grid g = getGrid(grid, time);

    for (size_t k = 0; k < g.pts.size(); ++k) {
        const GridPoint& gp = g.pts[k];
        const Point* values[ePointParamCount] = {&gp.p, &gp.n, &gp.s, &gp.e, &gp.w};
        for (int p = 0; p < ePointParamCount; ++p) {
            Double2DParam* param = _points[grid][p][layout.slots[k]];
            const unsigned int numKeys = param->getNumKeys();
            if ( (numKeys == 0) || (param->getKeyIndex(time, eKeySearchNear) == -1) ) {
                continue;
            }
            param->deleteKeyAtTime(time);
            if (numKeys == 1) {
                // no key is left: the grid keeps its shape, whatever value the host gives the param
                param->setValue(values[p]->x, values[p]->y);
            }
        }
    }
}

// Auto Visible: the Visible checkboxes that go with Output
void
GridWarpPlugin::showOutputGrids(double time)
{
    const OutputEnum output = getOutput(time);

    _visible[eGridSource]->setValue( (output == eOutputSource) || (output == eOutputDestinationWarped) || (output == eOutputMorph) );
    _visible[eGridDestination]->setValue( (output == eOutputDestination) || (output == eOutputSourceWarped) || (output == eOutputMorph) );
}

static bool
sameMatrix(const Matrix3x3& a,
           const Matrix3x3& b)
{
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            if (a(i, j) != b(i, j)) {
                return false;
            }
        }
    }

    return true;
}

const GridWarpOverlay::Layer*
GridWarpPlugin::overlayLayers(double time,
                              bool reread)
{
    if ( reread || (time != _layersTime) ) {
        _layersCurrent[0] = _layersCurrent[1] = false;
        _layersTime = time;
    }
    for (int g = 0; g < 2; ++g) {
        GridWarpOverlay::Layer& layer = _layers[g];
        layer.visible = _visible[g]->getValue();
        layer.editable = false;
        if (!layer.visible) {
            continue;
        }
        const Matrix3x3 toDisplay = getMovingTransform(g, time);
        layer.editable = !_locked[g]->getValue() && toDisplay.inverse(&layer.fromDisplay);
        const bool moved = !sameMatrix(toDisplay, layer.toDisplay);
        if (!_layersCurrent[g]) {
            layer.grid = getGrid(g, time);
        }
        if (!_layersCurrent[g] || moved) {
            layer.toDisplay = toDisplay;
            layer.display = GridWarpMesh::transformed(layer.grid, toDisplay);
        }
        _layersCurrent[g] = true;
        if ( _selection[g].size() != layer.grid.pts.size() ) {
            _selection[g].assign(layer.grid.pts.size(), false);
        }
    }

    return _layers;
}

void
GridWarpPlugin::clearOverlaySelection()
{
    for (Selection& selection : _selection) {
        selection.assign(selection.size(), false);
    }
}

static bool
hasKey(const std::vector<double>& times,
       double time)
{
    return std::any_of( times.begin(), times.end(), [time](double t) { return std::fabs(t - time) <= kTimeTolerance; } );
}

// The part of delta, just added to param at time (now v there), that its other keys take; times are the keys that the host
// reports now. A link or an expression keeps x or y from taking v: that coordinate doesn't ripple.
//
// For an expression, Natron may report two keys that are not there, at 0 and 1: nothing should ripple to them.
// - Natron 2.6 makes them up only when there is no real key. It no longer reports them after the edit, and setOverlayEdit()
//   skips the keys that are gone.
// - Natron 2.5 makes them up for any expression on x, whatever the real keys are, and reports the same two after the edit.
//   They are told from keys of the user by x, if the edit moves it, else by the key that the edit made at time, which is
//   missing. It may also be missing because Natron renders: it then sets the key later, and reports the old ones until then.
// If the edit is itself at 0 or 1 and both are still reported, they may be there or not, and this is a guess: when the edit
// moves x, which has the expression, y doesn't ripple to the other key, even if it is there; when it doesn't, the other key
// changes, and is added if it isn't there.
static OfxPointD
rippledChange(const Double2DParam& param,
              double time,
              const std::vector<double>& times,
              const Point& v,
              const OfxPointD& delta)
{
    const OfxPointD now = param.getValueAtTime(time);
    const bool tookX = (std::fabs(now.x - v.x) <= kPointTolerance), tookY = (std::fabs(now.y - v.y) <= kPointTolerance);
    const bool movesX = (std::fabs(delta.x) > kPointTolerance);
    if ( !(movesX && tookX) && (times == std::vector<double>{0., 1.}) && ( movesX || !hasKey(times, time) ) ) {
        return {0., 0.};
    }

    return {tookX ? delta.x : 0., tookY ? delta.y : 0.};
}

// The keys of param that an edit at time ripples to: those of Ripple Range, but the one at time
std::vector<GridWarpPlugin::Key>
GridWarpPlugin::rippledKeys(const Double2DParam& param,
                            double time) const
{
    const RippleRangeEnum range = ofxsChoiceToEnum(_rippleRange->getValue(), eRippleRangeRange).value_or(eRippleRangeAll);
    const auto fromTo = std::minmax( {_rippleFrom->getValue(), _rippleTo->getValue()} );
    std::vector<Key> keys;

    for ( double t : keyTimes(param) ) {
        const bool inRange = (range == eRippleRangeFromStart) ? (t < time) :
                             (range == eRippleRangeToEnd) ? (t > time) :
                             (range == eRippleRangeRange) ? ( (t >= fromTo.first) && (t <= fromTo.second) ) :
                             true;
        if ( inRange && (std::fabs(t - time) > kTimeTolerance) ) {
            keys.push_back( {t, param.getValueAtTime(t)} );
        }
    }

    return keys;
}

// The params of the range are enabled when they are used
void
GridWarpPlugin::enableRippleRange()
{
    const bool ripple = _ripple->getValue();
    const bool range = ripple && (_rippleRange->getValue() == eRippleRangeRange);

    _rippleRange->setEnabled(ripple);
    _rippleFrom->setEnabled(range);
    _rippleTo->setEnabled(range);
}

void
GridWarpPlugin::setOverlayEdit(double time,
                               const Layout& layout,
                               const Grid grids[2],
                               const Selection edited[2],
                               GridWarpOverlay::HandleEnum handle)
{
    static_assert( ( static_cast<int>(GridWarpOverlay::eHandlePoint) == ePointP ) &&
                   ( static_cast<int>(GridWarpOverlay::eHandleNorth) == ePointN ) &&
                   ( static_cast<int>(GridWarpOverlay::eHandleSouth) == ePointS ) &&
                   ( static_cast<int>(GridWarpOverlay::eHandleEast) == ePointE ) &&
                   ( static_cast<int>(GridWarpOverlay::eHandleWest) == ePointW ), "the handles are in the order of the point params" );
    const bool autoKey = _autoKey->getValue(), ripple = ripples();
    if ( !(getLayout(time) == layout) ) {
        return; // the lines have changed since the pen down
    }
    // one undo step for the whole edit, on the hosts that group the changes of a block
    EditBlock eb(*this, "Move GridWarp points", EditBlock::eBeginNow, EditBlock::eHostErrorsIgnore);
    for (int g = 0; g < 2; ++g) {
        for (size_t k = 0; k < edited[g].size(); ++k) {
            if (!edited[g][k]) {
                continue;
            }
            const GridPoint& gp = grids[g].pts[k];
            const Point* values[ePointParamCount] = {&gp.p, &gp.n, &gp.s, &gp.e, &gp.w};
            for (int p = 0; p < ePointParamCount; ++p) {
                Double2DParam* param = _points[g][p][layout.slots[k]];
                const bool changed = (p == handle) || (handle == GridWarpOverlay::eHandleCount);
                if ( autoKey || ( changed && (param->getNumKeys() > 0) ) ) {
                    const OfxPointD before = param->getValueAtTime(time);
                    const OfxPointD delta = {values[p]->x - before.x, values[p]->y - before.y};
                    // a transform of the points gives the tangents that it keeps back to rounding
                    const bool moved = (std::fabs(delta.x) > kRippleTolerance) || (std::fabs(delta.y) > kRippleTolerance);
                    const std::vector<Key> keys = (ripple && changed && moved) ? rippledKeys(*param, time) : std::vector<Key>();
                    param->setValueAtTime(time, values[p]->x, values[p]->y);
                    if ( keys.empty() ) {
                        continue;
                    }
                    const std::vector<double> times = keyTimes(*param);
                    const OfxPointD change = rippledChange(*param, time, times, *values[p], delta);
                    if ( (change.x == 0.) && (change.y == 0.) ) {
                        continue;
                    }
                    for (const Key& key : keys) {
                        if ( hasKey(times, key.time) ) {
                            param->setValueAtTime(key.time, key.value.x + change.x, key.value.y + change.y);
                        }
                    }
                } else if (changed) {
                    param->setValue(values[p]->x, values[p]->y);
                }
            }
        }
    }
    // for the hosts that don't send instanceChanged for a plug-in's own changes
    _layersCurrent[0] = _layersCurrent[1] = false;
}

OfxRGBColourD
GridWarpPlugin::overlayColour(int grid) const
{
    OfxRGBColourD c;
    _colour[grid]->getValue(c.r, c.g, c.b);

    return c;
}

// Natron's selection rectangle (ofxNatron.h, extension 7): the state is 0 when the user clears the selection (a pen
// down on an empty place, which starts a rectangle), 1 while the rectangle changes, and 2 at its end. A clear with
// shift keeps the selection, and the rectangle adds to the selection that it starts with, as in CornerPin
// (CornerPinPlugin::selectionRectangleChanged() has the details).
void
GridWarpPlugin::selectionRectangleChanged(double time)
{
#ifdef OFX_EXTENSIONS_NATRON
    const int state = _selectionRectangleState->getValue();
    if (state == 0) {
        if ( !isShiftDown() ) {
            clearOverlaySelection();
        }
    } else {
        const GridWarpOverlay::Layer* layers = overlayLayers(time);
        const OfxRectD r = getSelectionRectangle();
        for (int g = 0; g < 2; ++g) {
            if (_selectionRectangleLastState != 1) {
                _selectionBase[g] = _selection[g];
            }
            _selection[g] = GridWarpOverlay::marqueeSelection( layers[g], _selectionBase[g], {r.x1, r.y1}, {r.x2, r.y2} );
        }
    }
    _selectionRectangleLastState = state;
    redrawOverlays();
#else
    (void)time;
#endif
}

bool
GridWarpPlugin::isGridPointParam(const std::string& paramName) const
{
    for (int g = 0; g < 2; ++g) {
        const std::string prefix = kGridPrefix[g];
        if ( (paramName.size() > prefix.size() + 2) && (paramName.compare(0, prefix.size(), prefix) == 0) &&
             (paramName[prefix.size()] == '_') ) {
            return true;
        }
    }

    return false;
}

void
GridWarpPlugin::changedParam(const InstanceChangedArgs &args,
                             const std::string &paramName)
{
#ifdef OFX_EXTENSIONS_NATRON
    if (paramName == kNatronOfxParamSelectionRectangleState) {
        selectionRectangleChanged(args.time);

        return;
    }
#endif
    // clear a failed render's error (the convention of ofxsRenderFailsUnless, SupportExt's ofxsParamHelpers.h)
    clearPersistentMessage();
    const double time = args.time;
    // the overlay reads the points again (the points are too many to have the overlay depend on each of their params)
    _layersCurrent[0] = _layersCurrent[1] = false;
    // An edit block only for a button. The other changes also come from the host's undo and redo, where a block would be
    // a new undo step (Natron), which drops the steps to redo: what is set here is part of the user's change.
    if ( (paramName == gridParamName(eGridSource, kParamResizeSuffix)) ||
         (paramName == gridParamName(eGridDestination, kParamResizeSuffix)) ) {
        const int grid = (paramName == gridParamName(eGridSource, kParamResizeSuffix)) ? eGridSource : eGridDestination;
        // the destination grid's button: over the Destination, if it is connected
        Clip* clip = ( (grid == eGridDestination) && _dstInClip->isConnected() ) ? _dstInClip : _srcClip;
        beginEditBlock(paramName);
        resizeGridToImage(grid, clip, time);
        endEditBlock();
        redrawOverlays();
    } else if ( (paramName == gridParamName(eGridSource, kParamSetKeySuffix)) ||
                (paramName == gridParamName(eGridDestination, kParamSetKeySuffix)) ) {
        EditBlock eb(*this, paramName);
        const int grid = (paramName == gridParamName(eGridSource, kParamSetKeySuffix)) ? eGridSource : eGridDestination;
        setGrid(grid, getGrid(grid, time), time, /*setKeys=*/ true);
    } else if ( (paramName == gridParamName(eGridSource, kParamDeleteKeySuffix)) ||
                (paramName == gridParamName(eGridDestination, kParamDeleteKeySuffix)) ) {
        EditBlock eb(*this, paramName);
        deleteKeys( (paramName == gridParamName(eGridSource, kParamDeleteKeySuffix)) ? eGridSource : eGridDestination, time );
        redrawOverlays();
    } else if ( (paramName == kParamSubdivideColumns) || (paramName == kParamSubdivideRows) || (paramName == kParamSubdivideBoth) ) {
        subdivide(paramName != kParamSubdivideRows, paramName != kParamSubdivideColumns, time);
        redrawOverlays();
    } else if ( _autoVisible && ( (paramName == kParamOutput) || (paramName == kParamAutoVisible) ) &&
                (args.reason == eChangeUserEdit) && _autoVisible->getValue() ) {
        showOutputGrids(time);
    } else if ( (paramName == kParamRipple) || (paramName == kParamRippleRange) ) {
        enableRippleRange();
    } else if ( (paramName == kParamDivisions) && (args.reason == eChangeUserEdit) ) {
        divisionsChanged(time);
        redrawOverlays();
    } else if ( (args.reason == eChangeUserEdit) && isGridPointParam(paramName) ) {
        redrawOverlays();
    }
}

void
GridWarpPlugin::changedClip(const InstanceChangedArgs &args,
                            const std::string &clipName)
{
    // a new Source, while no point is edited: both grids fitted to its format.
    // No edit block, as in changedParam(): the host's undo and redo connect clips too.
    if ( (clipName == _srcClip->name()) && (args.reason == eChangeUserEdit) && _srcClip->isConnected() &&
         !isGridEdited(eGridSource, args.time) && !isGridEdited(eGridDestination, args.time) ) {
        resizeGridToImage(eGridSource, _srcClip, args.time);
        resizeGridToImage(eGridDestination, _srcClip, args.time);
        _layersCurrent[0] = _layersCurrent[1] = false;
        clearOverlaySelection(); // the points have other places
        redrawOverlays();
    }
}

// the sizes of the overlay's points and of the area around them that takes the pen, in screen pixels (CornerPin's)
constexpr double kOverlayPointSize = 5.;
constexpr double kOverlayPointTolerance = 6.;
constexpr double kOverlayLineWidth = 1.5;
constexpr OfxRGBColourD kSelectedColour = {1., 0.75, 0.};
constexpr OfxRGBColourD kRippleColour = {1., 0.2, 0.2};

// The viewer overlay: draws the visible grids, selects their points, and drags the selected points or one tangent.
//
// The params are set once, at the end of a drag: until then, the overlay draws its own copy of the grids. So a drag is
// one undo step, in one edit block, and a drag of many points sends the host nothing at each pen motion.
//
// A pen down on an empty place is left to a host that has its own selection rectangle (Natron, which also has its menu
// and its color pickers there; GridWarpPlugin::selectionRectangleChanged()). On the other hosts, the overlay draws the
// rectangle.
class GridWarpInteract
    : public OverlayInteract
{
public:
    GridWarpInteract(OfxInteractHandle handle,
                     ImageEffect* effect)
        : OverlayInteract(handle)
        , _plugin( dynamic_cast<GridWarpPlugin*>(effect) )
        , _drawMode( ofxsOverlayDrawModeForNewInteract() )
    {
        assert(_plugin);
        if ( effect->paramExists(kParamHiDPI) ) {
            _hiDPI = effect->fetchBooleanParam(kParamHiDPI);
            addParamToSlaveTo(_hiDPI);
        }
        // the params that change the overlay, but the points: they are too many, and the plug-in redraws the overlay
        // when one changes
        addParamToSlaveTo( effect->fetchBooleanParam(kParamUseSourceTransform) );
        addParamToSlaveTo( effect->fetchIntParam(kParamGridColumns) );
        addParamToSlaveTo( effect->fetchIntParam(kParamGridRows) );
        addParamToSlaveTo( effect->fetchStringParam(kParamGridLayout) );
        addParamToSlaveTo( effect->fetchChoiceParam(kParamTool) );
        addParamToSlaveTo( effect->fetchBooleanParam(kParamTransformHandle) );
        addParamToSlaveTo( effect->fetchBooleanParam(kParamRipple) );
        addParamToSlaveTo( effect->fetchBooleanParam(kParamLabelPoints) );
        addParamToSlaveTo( effect->fetchRGBParam(kParamSourceColor) );
        addParamToSlaveTo( effect->fetchRGBParam(kParamDestinationColor) );
        for (int g = 0; g < 2; ++g) {
            for (const char* suffix : {kParamVisibleSuffix, kParamLockedSuffix, kParamInvertSuffix}) {
                addParamToSlaveTo( effect->fetchBooleanParam( gridParamName(g, suffix) ) );
            }
            for (const char* suffix : {kParamTranslateSuffix, kParamScaleSuffix, kParamCenterSuffix}) {
                addParamToSlaveTo( effect->fetchDouble2DParam( gridParamName(g, suffix) ) );
            }
            for (const char* suffix : {kParamRotateSuffix, kParamSkewXSuffix, kParamSkewYSuffix}) {
                addParamToSlaveTo( effect->fetchDoubleParam( gridParamName(g, suffix) ) );
            }
            addParamToSlaveTo( effect->fetchChoiceParam( gridParamName(g, kParamSkewOrderSuffix) ) );
            for (int row = 1; row <= 3; ++row) {
                addParamToSlaveTo( effect->fetchDouble3DParam( gridParamName(g, kParamMatrixSuffix) + std::to_string(row) ) );
            }
        }
    }

    bool draw(const DrawArgs &args) OVERRIDE FINAL;
    bool penMotion(const PenArgs &args) OVERRIDE FINAL;
    bool penDown(const PenArgs &args) OVERRIDE FINAL;
    bool penUp(const PenArgs &args) OVERRIDE FINAL;
    bool keyDown(const KeyArgs &args) OVERRIDE FINAL;
    bool keyRepeat(const KeyArgs &args) OVERRIDE FINAL;
    void loseFocus(const FocusArgs &args) OVERRIDE FINAL;

private:
    enum StateEnum
    {
        eStateIdle = 0,
        eStateDragging, // the selected points, by one of them or by their box, or one tangent
        eStateMarquee, // our selection rectangle
        eStateBoundary, // the rectangle of Draw Boundary
    };

    // what a drag needs, from pen down to pen up
    struct Drag
    {
        double time = 0.; // of the pen down: the keys are set there
        Layout layout; // at pen down
        Hit hit; // what the pen took
        Hit other; // the same in the other grid, if it is at the same place
        Point end[2]; // where the tangent was shown at pen down, in each grid
        BoxHandleEnum boxHandle = GridWarpOverlay::eBoxHandleNone; // or the handle of the box that it took
        Box box; // at pen down
        Matrix3x3 transform; // of the points by the box, so far
        bool shift = false; // at pen down
        GridWarpOverlay::Layer layers[2]; // at pen down
        Selection selected[2]; // at pen down
        Selection edited[2]; // the points that change
        Grid grids[2]; // the layers' grids, edited so far
        bool moved = false;
    };

    void drawGrid(OverlayDraw& d, const Grid& grid, const Selection& selected, const OfxRGBColourD& colour, int gridIndex, double l,
                  const OfxPointD& pixelScale);
    void drawLabels(OverlayDraw& d, const Grid& grid, const Selection& selected, const Selection& others, int gridIndex,
                    const OfxPointD& pixelScale, double screenPixelRatio) const;
    void drawBox(OverlayDraw& d, const Box& box, const Matrix3x3& m, double l, const OfxPointD& pixelScale);
    Box selectionBox(const GridWarpOverlay::Layer layers[2], const OfxPointD& pixelScale) const;
    BoxHandleEnum takenBoxHandle() const { return (_state == eStateDragging) ? _drag.boxHandle : _hoverBox; }
    void hitEdit(const GridWarpOverlay::Layer layers[2], const OfxPointD& pixelScale, Hit* hit, BoxHandleEnum* boxHandle) const;
    void drawRippleOutline(OverlayDraw& d, double l, const OfxPointD& pixelScale);
    void drawToolLine(OverlayDraw& d, const GridWarpOverlay::Layer layers[2], double l, const OfxPointD& pixelScale);
    void startDrag(double time, const Hit& hit, const Hit& other, BoxHandleEnum boxHandle, bool shift,
                   const GridWarpOverlay::Layer layers[2], const OfxPointD& pixelScale);
    void moveDrag(const OfxPointD& delta);
    void selectInMarquee(double time);
    void abandon();
    void cancel();
    bool nudge(double time, int keySymbol);

    GridWarpPlugin* _plugin;
    BooleanParam* _hiDPI = nullptr;
    OverlayDrawModeEnum _drawMode; // set by the descriptor that created the interact, see ofxsOverlayDraw.h
    StateEnum _state = eStateIdle;
    bool _penDownTrapped = false; // the last pen down was trapped: so is its pen up
    Hit _hover; // under the pen
    Hit _hoverOther; // the same in the other grid, if it is at the same place: the pen takes both
    BoxHandleEnum _hoverBox = GridWarpOverlay::eBoxHandleNone; // the handle of the box under the pen
    std::string _refusal; // why the last pen down did nothing: shown at its pen up, which a dialog would take from the host
    LineHit _hoverLine; // the line under the pen, with the tools that take lines
    OfxPointD _penDown = {0., 0.};
    OfxPointD _pen = {0., 0.};
    Drag _drag;
    Selection _marqueeBase[2]; // the selection when the marquee started
};

// One pass of draw(): the lines, then the tangents of the selected points, then the points. l is 1 for the drawing and
// 0 for its shadow.
void
GridWarpInteract::drawGrid(OverlayDraw& d,
                           const Grid& grid,
                           const Selection& selected,
                           const OfxRGBColourD& colour,
                           int gridIndex,
                           double l,
                           const OfxPointD& pixelScale)
{
    std::vector<OfxPointD> line;

    d.glColor3d(colour.r * l, colour.g * l, colour.b * l);
    for (const bool alongRow : {true, false}) {
        const int count = alongRow ? grid.rows : grid.cols;
        for (int j = 0; j < count; ++j) {
            GridWarpOverlay::gridLine(grid, alongRow, j, pixelScale, &line);
            d.glBegin(GL_LINE_STRIP);
            for (const OfxPointD& p : line) {
                d.glVertex2d(p.x, p.y);
            }
            d.glEnd();
        }
    }
    // the tangents, a bit darker, then the points: green under the pen, else orange if selected
    const double darken = 0.8;
    d.glColor3d(colour.r * darken * l, colour.g * darken * l, colour.b * darken * l);
    d.glBegin(GL_LINES);
    for (int k = 0; k < static_cast<int>( grid.pts.size() ); ++k) {
        for (int h = GridWarpOverlay::eHandleNorth; selected[k] && h <= GridWarpOverlay::eHandleWest; ++h) {
            const GridWarpOverlay::HandleEnum handle = static_cast<GridWarpOverlay::HandleEnum>(h);
            if ( GridWarpOverlay::hasHandle(grid, k, handle) ) {
                const Point q = GridWarpOverlay::shownHandlePosition(grid, k, handle, pixelScale);
                d.glVertex2d(grid.pts[k].p.x, grid.pts[k].p.y);
                d.glVertex2d(q.x, q.y);
            }
        }
    }
    d.glEnd();
    d.glBegin(GL_POINTS);
    for (int k = 0; k < static_cast<int>( grid.pts.size() ); ++k) {
        for (int h = GridWarpOverlay::eHandlePoint; h <= (selected[k] ? GridWarpOverlay::eHandleWest : GridWarpOverlay::eHandlePoint); ++h) {
            Hit hit;
            hit.grid = gridIndex;
            hit.point = k;
            hit.handle = static_cast<GridWarpOverlay::HandleEnum>(h);
            if ( !GridWarpOverlay::hasHandle(grid, k, hit.handle) ) {
                continue;
            }
            if ( (hit == _hover) || (hit == _hoverOther) ) {
                d.glColor3d(0., 1. * l, 0.);
            } else if ( selected[k] && (hit.handle == GridWarpOverlay::eHandlePoint) ) {
                d.glColor3d(kSelectedColour.r * l, kSelectedColour.g * l, kSelectedColour.b * l);
            } else {
                d.glColor3d(colour.r * l, colour.g * l, colour.b * l);
            }
            const Point q = GridWarpOverlay::shownHandlePosition(grid, k, hit.handle, pixelScale);
            d.glVertex2d(q.x, q.y);
        }
    }
    d.glEnd();
}

// The column and row of the selected points, in white on dark, to be read on any image. The font is the host's, or, with
// OpenGL, a bitmap font, whose size is in device pixels: a larger one where a screen pixel has several of them. The
// width of the dark box is an estimate.
//
// The labels are above the points of the destination grid and below those of the source grid, as both often have points at
// the same place. One that would leave the format, where the viewer may end, is on the other side, past the label of the same
// point of the other grid if there is one (others: its selected points, none if it is hidden).
void
GridWarpInteract::drawLabels(OverlayDraw& d,
                             const Grid& grid,
                             const Selection& selected,
                             const Selection& others,
                             int gridIndex,
                             const OfxPointD& pixelScale,
                             double screenPixelRatio) const
{
    const bool large = screenPixelRatio >= 1.5;
    const TextRenderer::Font font = large ? TextRenderer::FONT_HELVETICA_18 : TextRenderer::FONT_HELVETICA_12;
    const double fontScale = (large ? 1.5 : 1.) / screenPixelRatio;
    // in screen pixels
    const double characterWidth = 7. * fontScale, ascent = 11. * fontScale, descent = 4. * fontScale;
    constexpr double kMargin = 4.;
    const double offset = kOverlayPointSize + kMargin; // from the point to the box
    const double height = ascent + descent;
    const OfxRectD format = _plugin->getFormat();

    for (size_t k = 0; k < grid.pts.size(); ++k) {
        if (!selected[k]) {
            continue;
        }
        const Point& p = grid.pts[k].p;
        const std::string label = GridWarpOverlay::pointLabel( grid, static_cast<int>(k) );
        bool above = (gridIndex == eGridDestination);
        const double end = p.y + (above ? 1. : -1.) * (offset + height) * pixelScale.y;
        const bool outside = above ? (end > format.y2) : (end < format.y1);
        above = (above != outside);
        const double row = (outside && (k < others.size()) && others[k]) ? height : 0.;
        const double baseline = descent + (above ? offset + row : -offset - row - height);
        const double width = characterWidth * static_cast<double>( label.size() ) + 2. * kMargin;
        const bool left = p.x + (offset + width) * pixelScale.x > format.x2;
        const double x1 = p.x + (left ? -offset - width : offset) * pixelScale.x;
        const double x2 = x1 + width * pixelScale.x;
        const double y1 = p.y + (baseline - descent) * pixelScale.y, y2 = p.y + (baseline + ascent) * pixelScale.y;
        d.glColor4f(0.f, 0.f, 0.f, 0.6f);
        d.glBegin(GL_POLYGON);
        d.glVertex2d(x1, y1);
        d.glVertex2d(x2, y1);
        d.glVertex2d(x2, y2);
        d.glVertex2d(x1, y2);
        d.glEnd();
        d.glColor3d(1., 1., 1.);
        d.bitmapString( x1 + kMargin * pixelScale.x, p.y + baseline * pixelScale.y, label.c_str(), font );
    }
}

// The box around the selected points, if the user wants it
Box
GridWarpInteract::selectionBox(const GridWarpOverlay::Layer layers[2],
                               const OfxPointD& pixelScale) const
{
    if ( (_plugin->getTool() != eToolEdit) || !_plugin->showsTransformHandle() ) {
        return Box();
    }

    return GridWarpOverlay::selectionBox(layers, _plugin->overlaySelection(), pixelScale);
}

// What the pen takes with the Edit tool: a point, unless a tangent is nearer; the centre of the box; a tangent; or another
// handle of the box. The centre comes before the tangents: else a drag of it would bend one curve instead of moving the
// points. A tangent under it is taken when its point is selected alone: there is no box then.
void
GridWarpInteract::hitEdit(const GridWarpOverlay::Layer layers[2],
                          const OfxPointD& pixelScale,
                          Hit* hit,
                          BoxHandleEnum* boxHandle) const
{
    *hit = GridWarpOverlay::hitTest(layers, _plugin->overlaySelection(), _pen, pixelScale, kOverlayPointTolerance);
    *boxHandle = GridWarpOverlay::eBoxHandleNone;
    if ( hit->valid() && (hit->handle == GridWarpOverlay::eHandlePoint) ) {
        return;
    }
    *boxHandle = GridWarpOverlay::hitBox(selectionBox(layers, pixelScale), _pen, pixelScale, kOverlayPointTolerance);
    if (*boxHandle == GridWarpOverlay::eBoxHandleCenter) {
        *hit = Hit();
    } else if ( hit->valid() ) {
        *boxHandle = GridWarpOverlay::eBoxHandleNone;
    }
}

// The box, moved by m: its sides, a cross at its centre, its handles, and a line to the rotation handle
void
GridWarpInteract::drawBox(OverlayDraw& d,
                          const Box& box,
                          const Matrix3x3& m,
                          double l,
                          const OfxPointD& pixelScale)
{
    const auto at = [&](BoxHandleEnum h) { return GridWarpMesh::mapPoint( m, GridWarpOverlay::boxHandlePosition(box, h) ); };
    const Point center = at(GridWarpOverlay::eBoxHandleCenter);
    const double cross = 2. * kOverlayPointSize;

    d.glColor3d(0.8 * l, 0.8 * l, 0.8 * l);
    d.glBegin(GL_LINES);
    const auto line = [&d](const Point& a, const Point& b) {
        d.glVertex2d(a.x, a.y);
        d.glVertex2d(b.x, b.y);
    };
    line( at(GridWarpOverlay::eBoxHandleSouthWest), at(GridWarpOverlay::eBoxHandleSouthEast) );
    line( at(GridWarpOverlay::eBoxHandleSouthEast), at(GridWarpOverlay::eBoxHandleNorthEast) );
    line( at(GridWarpOverlay::eBoxHandleNorthEast), at(GridWarpOverlay::eBoxHandleNorthWest) );
    line( at(GridWarpOverlay::eBoxHandleNorthWest), at(GridWarpOverlay::eBoxHandleSouthWest) );
    line( at(GridWarpOverlay::eBoxHandleNorth), at(GridWarpOverlay::eBoxHandleRotate) );
    line( {center.x - cross * pixelScale.x, center.y}, {center.x + cross * pixelScale.x, center.y} );
    line( {center.x, center.y - cross * pixelScale.y}, {center.x, center.y + cross * pixelScale.y} );
    d.glEnd();
    const BoxHandleEnum taken = takenBoxHandle();
    d.glBegin(GL_POINTS);
    for (int h = GridWarpOverlay::eBoxHandleCenter; h < GridWarpOverlay::eBoxHandleCount; ++h) {
        const Point p = at( static_cast<BoxHandleEnum>(h) );
        if (h == taken) {
            d.glColor3d(0., 1. * l, 0.);
        } else {
            d.glColor3d(0.8 * l, 0.8 * l, 0.8 * l);
        }
        d.glVertex2d(p.x, p.y);
    }
    d.glEnd();
}

// The sign that Ripple is on: a red outline around the image, a few pixels outside it, where the grids don't hide it
void
GridWarpInteract::drawRippleOutline(OverlayDraw& d,
                                    double l,
                                    const OfxPointD& pixelScale)
{
    const OfxRectD r = _plugin->getFormat();
    const double x = kOverlayPointSize * pixelScale.x, y = kOverlayPointSize * pixelScale.y;

    d.glColor3d(kRippleColour.r * l, kRippleColour.g * l, kRippleColour.b * l);
    d.glBegin(GL_LINE_LOOP);
    d.glVertex2d(r.x1 - x, r.y1 - y);
    d.glVertex2d(r.x2 + x, r.y1 - y);
    d.glVertex2d(r.x2 + x, r.y2 + y);
    d.glVertex2d(r.x1 - x, r.y2 + y);
    d.glEnd();
}

// The line that a click would add, in green (Insert), or remove, in red (Delete)
void
GridWarpInteract::drawToolLine(OverlayDraw& d,
                               const GridWarpOverlay::Layer layers[2],
                               double l,
                               const OfxPointD& pixelScale)
{
    const bool insert = (_plugin->getTool() == eToolInsert);
    std::vector<OfxPointD> line;

    d.glColor3d( insert ? 0. : l, insert ? l : 0., 0. );
    for (int g = 0; g < 2; ++g) {
        if (!layers[g].visible) {
            continue;
        }
        if (insert) {
            const Grid grid = GridWarpPlugin::withLine(layers[g].grid, _hoverLine);
            if ( !grid.valid() ) {
                continue;
            }
            GridWarpOverlay::gridLine(GridWarpMesh::transformed(grid, layers[g].toDisplay), /*alongRow=*/ !_hoverLine.row,
                                      static_cast<int>( std::ceil(_hoverLine.u) ), pixelScale, &line);
        } else {
            if ( _hoverLine.line >= (_hoverLine.row ? layers[g].display.rows : layers[g].display.cols) ) {
                continue; // the grids have changed since the last pen motion
            }
            GridWarpOverlay::gridLine(layers[g].display, _hoverLine.row, _hoverLine.line, pixelScale, &line);
        }
        d.glBegin(GL_LINE_STRIP);
        for (const OfxPointD& p : line) {
            d.glVertex2d(p.x, p.y);
        }
        d.glEnd();
    }
}

bool
GridWarpInteract::draw(const DrawArgs &args)
{
    OverlayDraw d(args, _drawMode); // OpenGL in V1 draws, the DrawSuite in V2 draws
    if ( !d.canDraw() ) {
        return false; // a V2 draw without a draw context, or a V1 draw without OpenGL
    }
    const bool dragging = (_state == eStateDragging);
    const GridWarpOverlay::Layer* layers = dragging ? _drag.layers : _plugin->overlayLayers(args.time);
    const Selection* selected = dragging ? _drag.selected : _plugin->overlaySelection();
    const bool ripples = _plugin->ripples();
    if ( !layers[0].visible && !layers[1].visible && !ripples && (_state != eStateMarquee) && (_state != eStateBoundary) ) {
        return false;
    }
    Grid edited[2];
    OfxRGBColourD colours[2];
    for (int g = 0; g < 2; ++g) {
        if (dragging && layers[g].visible) {
            edited[g] = GridWarpMesh::transformed(_drag.grids[g], layers[g].toDisplay);
        }
        colours[g] = _plugin->overlayColour(g);
    }

    // the box follows the drag of the points; it is hidden while a tangent is dragged or points are selected
    Box box;
    Matrix3x3 boxTransform(1., 0., 0., 0., 1., 0., 0., 0., 1.);
    if (dragging) {
        if ( !_drag.hit.valid() || (_drag.hit.handle == GridWarpOverlay::eHandlePoint) ) {
            box = _drag.box;
            boxTransform = _drag.transform;
        }
    } else if (_state == eStateIdle) {
        box = selectionBox(layers, args.pixelScale);
    }

    // how much to translate GL_PROJECTION to get exactly one pixel on screen (0 for a degenerate viewport or projection)
    OfxPointD shadow;
    {
        GLdouble projection[16];
        d.glGetDoublev(GL_PROJECTION_MATRIX, projection);
        GLint viewport[4];
        d.glGetIntegerv(GL_VIEWPORT, viewport);
        const double denx = projection[0] * viewport[2];
        const double deny = projection[5] * viewport[3];
        shadow.x = (denx != 0.) ? 2. / denx : 0.;
        shadow.y = (deny != 0.) ? 2. / deny : 0.;
    }
    double screenPixelRatio = ( _hiDPI && _hiDPI->getValue() ) ? 2. : 1.;
#ifdef OFX_EXTENSIONS_NATRON
    screenPixelRatio *= OverlayDraw::hostScreenPixelRatio(args); // 1 if the host does not set it
#endif
    screenPixelRatio = d.overlayScreenPixelRatio(screenPixelRatio); // DrawSuite: 1

    d.glEnable(GL_LINE_SMOOTH);
    d.glEnable(GL_BLEND);
    d.glHint(GL_LINE_SMOOTH_HINT, GL_DONT_CARE);
    d.glLineWidth( static_cast<float>(kOverlayLineWidth * screenPixelRatio) );
    d.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    d.glPointSize( static_cast<float>(kOverlayPointSize * screenPixelRatio) );
    // l = 0: the shadow, l = 1: the drawing. With the DrawSuite, no shadow (the host's job).
    for (int l = d.usesDrawSuite() ? 1 : 0; l < 2; ++l) {
        if ( !d.usesDrawSuite() ) {
            const int direction = (l == 0) ? 1 : -1;
            d.glMatrixMode(GL_PROJECTION);
            d.glTranslated(direction * shadow.x, -direction * shadow.y, 0);
            d.glMatrixMode(GL_MODELVIEW);
        }
        if (ripples) {
            d.glLineWidth( static_cast<float>(2. * kOverlayLineWidth * screenPixelRatio) );
            drawRippleOutline(d, l, args.pixelScale);
            d.glLineWidth( static_cast<float>(kOverlayLineWidth * screenPixelRatio) );
        }
        // under the points, which the pen takes first, and the tangents
        if (box.valid) {
            drawBox(d, box, boxTransform, l, args.pixelScale);
        }
        for (int g = 0; g < 2; ++g) {
            if (layers[g].visible) {
                drawGrid(d, dragging ? edited[g] : layers[g].display, selected[g], colours[g], g, l, args.pixelScale);
            }
        }
        // the centre of the box again, where the pen takes it, over a tangent that may hide it
        if ( box.valid && (takenBoxHandle() == GridWarpOverlay::eBoxHandleCenter) ) {
            const Point p = GridWarpMesh::mapPoint( boxTransform, GridWarpOverlay::boxHandlePosition(box, GridWarpOverlay::eBoxHandleCenter) );
            d.glColor3d(0., 1. * l, 0.);
            d.glBegin(GL_POINTS);
            d.glVertex2d(p.x, p.y);
            d.glEnd();
        }
        if ( !dragging && (_plugin->getTool() != eToolEdit) && _hoverLine.valid() ) {
            drawToolLine(d, layers, l, args.pixelScale);
        }
        if ( (_state == eStateMarquee) || (_state == eStateBoundary) ) {
            d.glColor3d(0.8 * l, 0.8 * l, 0.8 * l);
            d.glBegin(GL_LINE_LOOP);
            d.glVertex2d(_penDown.x, _penDown.y);
            d.glVertex2d(_pen.x, _penDown.y);
            d.glVertex2d(_pen.x, _pen.y);
            d.glVertex2d(_penDown.x, _pen.y);
            d.glEnd();
        }
    }
    // over both grids, and without a shadow: they have their own dark box
    for (int g = 0; g < 2; ++g) {
        if ( layers[g].visible && _plugin->labelsPoints() ) {
            drawLabels(d, dragging ? edited[g] : layers[g].display, selected[g], layers[1 - g].visible ? selected[1 - g] : Selection(), g,
                       args.pixelScale, screenPixelRatio);
        }
    }

    return true;
}

// The drag of hit, and of other if it is valid (the same point or tangent of the other grid), or of a handle of the box
void
GridWarpInteract::startDrag(double time,
                            const Hit& hit,
                            const Hit& other,
                            BoxHandleEnum boxHandle,
                            bool shift,
                            const GridWarpOverlay::Layer layers[2],
                            const OfxPointD& pixelScale)
{
    _state = eStateDragging;
    _drag.time = time;
    _drag.layout = _plugin->getLayout(time);
    _drag.hit = hit;
    _drag.other = other;
    _drag.boxHandle = boxHandle;
    _drag.box = selectionBox(layers, pixelScale);
    _drag.transform = Matrix3x3(1., 0., 0., 0., 1., 0., 0., 0., 1.);
    _drag.shift = shift;
    _drag.moved = false;
    const Selection* selection = _plugin->overlaySelection();
    for (int g = 0; g < 2; ++g) {
        _drag.layers[g] = layers[g];
        _drag.selected[g] = selection[g];
        _drag.grids[g] = layers[g].grid;
        if (!layers[g].editable) {
            _drag.edited[g].clear();
        } else if ( !hit.valid() || (hit.handle == GridWarpOverlay::eHandlePoint) ) {
            _drag.edited[g] = selection[g];
        } else {
            _drag.edited[g].assign(selection[g].size(), false);
            if ( (hit.grid == g) || (other.grid == g) ) {
                _drag.edited[g][hit.point] = true;
                _drag.end[g] = GridWarpOverlay::shownHandlePosition(layers[g].display, hit.point, hit.handle, pixelScale);
            }
        }
    }
}

// The dragged grids, for a pen at delta from its pen down
void
GridWarpInteract::moveDrag(const OfxPointD& delta)
{
    const bool byBox = (_drag.boxHandle > GridWarpOverlay::eBoxHandleCenter); // a scale or a rotation
    _drag.transform = GridWarpOverlay::boxTransform(_drag.box, byBox ? _drag.boxHandle : GridWarpOverlay::eBoxHandleCenter, delta,
                                                    /*uniform=*/ _plugin->isShiftDown());
    for (int g = 0; g < 2; ++g) {
        const Selection& edited = _drag.edited[g];
        if ( std::find(edited.begin(), edited.end(), true) == edited.end() ) {
            continue;
        }
        _drag.grids[g] = byBox ? GridWarpOverlay::transformPoints(_drag.layers[g], edited, _drag.transform) :
                         (_drag.hit.handle == GridWarpOverlay::eHandlePoint) ?
                         GridWarpOverlay::dragPoints(_drag.layers[g], edited, delta) :
                         GridWarpOverlay::dragTangent(_drag.layers[g], _drag.hit.point, _drag.hit.handle,
                                                      {_drag.end[g].x + delta.x, _drag.end[g].y + delta.y});
    }
    _drag.moved = true;
}

// The selection of the marquee between the pen down and _pen
void
GridWarpInteract::selectInMarquee(double time)
{
    const GridWarpOverlay::Layer* layers = _plugin->overlayLayers(time);
    for (int g = 0; g < 2; ++g) {
        _plugin->overlaySelection()[g] = GridWarpOverlay::marqueeSelection(layers[g], _marqueeBase[g], _penDown, _pen);
    }
}

// Ends a drag or a marquee, without changing the params
void
GridWarpInteract::abandon()
{
    _state = eStateIdle;
    _hover = _hoverOther = Hit();
    _hoverBox = GridWarpOverlay::eBoxHandleNone;
    _hoverLine = LineHit();
    _refusal.clear();
    _penDownTrapped = false;
}

// Cancels the drag or the marquee, whose pen up is still to come
void
GridWarpInteract::cancel()
{
    if (_state == eStateMarquee) {
        for (int g = 0; g < 2; ++g) {
            _plugin->overlaySelection()[g] = _marqueeBase[g];
        }
    }
    abandon();
    _penDownTrapped = true;
    _plugin->redrawOverlays();
}

bool
GridWarpInteract::penMotion(const PenArgs &args)
{
    const bool moved = (args.penPosition.x != _pen.x) || (args.penPosition.y != _pen.y);
    _pen = args.penPosition;
    if (_state == eStateDragging) {
        if (moved) {
            moveDrag( {_pen.x - _penDown.x, _pen.y - _penDown.y} );
            _plugin->redrawOverlays();
        }

        return true;
    }
    if ( (_state == eStateMarquee) || (_state == eStateBoundary) ) {
        if (_state == eStateMarquee) {
            selectInMarquee(args.time);
        }
        _plugin->redrawOverlays();

        return true;
    }
    const GridWarpOverlay::Layer* layers = _plugin->overlayLayers(args.time);
    if (_plugin->getTool() != eToolEdit) {
        LineHit hover = GridWarpOverlay::hitLine(layers, _pen, args.pixelScale, kOverlayPointTolerance);
        if ( (_plugin->getTool() == eToolBoundary) ||
             ( hover.valid() && !_plugin->lineRefusal(args.time, hover).empty() ) ) {
            hover = LineHit();
        }
        if ( (hover != _hoverLine) || _hover.valid() || (_hoverBox != GridWarpOverlay::eBoxHandleNone) ) {
            _hoverLine = hover;
            _hover = _hoverOther = Hit();
            _hoverBox = GridWarpOverlay::eBoxHandleNone;
            _plugin->redrawOverlays();
        }
#ifdef OFX_EXTENSIONS_NATRON
        setCursor(kOfxInteractCursorDefault);
#endif

        return false;
    }
    Hit hover;
    BoxHandleEnum hoverBox;
    hitEdit(layers, args.pixelScale, &hover, &hoverBox);
    const Hit hoverOther = GridWarpOverlay::coincidentHit(layers, hover, args.pixelScale);
    if ( (hover != _hover) || (hoverOther != _hoverOther) || (hoverBox != _hoverBox) ) {
        _hoverBox = hoverBox;
        _hover = hover;
        _hoverOther = hoverOther;
        _plugin->redrawOverlays();
    }
#ifdef OFX_EXTENSIONS_NATRON
    // does nothing on the hosts without interact cursors
    setCursor( ( _hover.valid() || (_hoverBox != GridWarpOverlay::eBoxHandleNone) ) ? kOfxInteractCursorMove : kOfxInteractCursorDefault );
#endif

    return false;
}

bool
GridWarpInteract::penDown(const PenArgs &args)
{
    abandon(); // the host may not have sent the last pen up
    // the points are read again: the host may have changed them without telling the plug-in (a linked param)
    const GridWarpOverlay::Layer* layers = _plugin->overlayLayers(args.time, /*reread=*/ true);
    Selection* selection = _plugin->overlaySelection();
    _penDown = _pen = args.penPosition;
    if (_plugin->getTool() == eToolBoundary) {
        if ( (layers[0].visible || layers[1].visible) && ( _plugin->isLocked(eGridSource) || _plugin->isLocked(eGridDestination) ) ) {
            _refusal = "Unlock both grids to draw a boundary: it replaces both.";
            _penDownTrapped = true;

            return true;
        }
        if ( !_plugin->canDrawBoundary(args.time) ) {
            return false;
        }
        _state = eStateBoundary;
        _penDownTrapped = true;

        return true;
    }
    if (_plugin->getTool() != eToolEdit) {
        // the lines of a locked grid too, to say why they don't change
        GridWarpOverlay::Layer shown[2] = {layers[0], layers[1]};
        for (int g = 0; g < 2; ++g) {
            shown[g].editable = layers[g].editable || ( layers[g].visible && _plugin->isLocked(g) );
        }
        LineHit line = GridWarpOverlay::hitLine(layers, _pen, args.pixelScale, kOverlayPointTolerance);
        if ( !line.valid() ) {
            line = GridWarpOverlay::hitLine(shown, _pen, args.pixelScale, kOverlayPointTolerance);
        }
        if ( !line.valid() ) {
            return false;
        }
        _penDownTrapped = true;
        _refusal = _plugin->lineRefusal(args.time, line);
        if ( !_refusal.empty() ) {
            return true;
        }
        if (_plugin->getTool() == eToolInsert) {
            _plugin->insertLine(args.time, line);
        } else {
            _plugin->deleteLine(args.time, line);
        }
        _plugin->redrawOverlays();

        return true;
    }
    Hit hit;
    BoxHandleEnum boxHandle;
    hitEdit(layers, args.pixelScale, &hit, &boxHandle);
    const bool shift = _plugin->isShiftDown();
    if ( !hit.valid() ) {
        if (boxHandle != GridWarpOverlay::eBoxHandleNone) {
            _penDownTrapped = true;
            startDrag(args.time, Hit(), Hit(), boxHandle, shift, layers, args.pixelScale);
            _plugin->redrawOverlays();

            return true;
        }
        if ( _plugin->hostDrawsSelectionRectangle() || ( !layers[0].editable && !layers[1].editable ) ) {
            return false;
        }
        if (!shift) {
            _plugin->clearOverlaySelection();
        }
        for (int g = 0; g < 2; ++g) {
            _marqueeBase[g] = selection[g];
        }
        _state = eStateMarquee;
        _penDownTrapped = true;
        _plugin->redrawOverlays();

        return true;
    }
    _penDownTrapped = true;
    const Hit other = GridWarpOverlay::coincidentHit(layers, hit, args.pixelScale);
    _hover = hit;
    _hoverOther = other;
    bool drag = true;
    if (hit.handle == GridWarpOverlay::eHandlePoint) {
        // of two points at the same place, the user sees both as one: selected if either is
        const bool wasSelected = selection[hit.grid][hit.point] || ( other.valid() && selection[other.grid][other.point] );
        if (!shift && !wasSelected) {
            _plugin->clearOverlaySelection();
        }
        drag = !shift || !wasSelected; // a shift-click on a selected point removes it from the selection
        selection[hit.grid][hit.point] = drag;
        if ( other.valid() ) {
            selection[other.grid][other.point] = drag;
        }
        if (drag) {
            // and the other selected points: they may have been selected while the other grid was hidden
            GridWarpOverlay::selectCoincident(layers, args.pixelScale, selection);
        }
    }
    if (drag) {
        startDrag(args.time, hit, other, GridWarpOverlay::eBoxHandleNone, shift, layers, args.pixelScale);
    }
    _plugin->redrawOverlays();

    return true;
}

bool
GridWarpInteract::penUp(const PenArgs &args)
{
    if ( (args.penPosition.x != _pen.x) || (args.penPosition.y != _pen.y) ) {
        // the last motion comes with the pen up on some hosts
        _pen = args.penPosition;
        if (_state == eStateDragging) {
            moveDrag( {_pen.x - _penDown.x, _pen.y - _penDown.y} );
        } else if (_state == eStateMarquee) {
            selectInMarquee(args.time);
        }
    }
    const bool edited = (_state == eStateDragging) && _drag.moved;
    if ( (_state == eStateDragging) && !_drag.moved && !_drag.shift && _drag.hit.valid() && (_drag.hit.handle == GridWarpOverlay::eHandlePoint) ) {
        // a click, which selects that point alone (at pen up: the pen down may start a drag of the whole selection)
        _plugin->clearOverlaySelection();
        const bool sameLines = _plugin->getLayout(args.time) == _drag.layout; // they may have changed since the pen down
        for (const Hit& h : {_drag.hit, _drag.other}) {
            if ( h.valid() && sameLines && (_plugin->overlaySelection()[h.grid].size() == _drag.selected[h.grid].size()) ) {
                _plugin->overlaySelection()[h.grid][h.point] = true;
            }
        }
    }
    // a rectangle of a few pixels is a click
    const bool boundary = (_state == eStateBoundary) && (std::fabs(_pen.x - _penDown.x) > kOverlayPointTolerance * args.pixelScale.x) &&
                          (std::fabs(_pen.y - _penDown.y) > kOverlayPointTolerance * args.pixelScale.y);
    const bool trapped = _penDownTrapped;
    _state = eStateIdle;
    _penDownTrapped = false;
    if (edited) {
        _plugin->setOverlayEdit( _drag.time, _drag.layout, _drag.grids, _drag.edited, (_drag.boxHandle > GridWarpOverlay::eBoxHandleCenter) ?
                                 GridWarpOverlay::eHandleCount : _drag.hit.handle );
    }
    if (boundary) {
        _plugin->drawBoundary(args.time, _penDown, _pen);
    }
    if (trapped) {
        _plugin->redrawOverlays();
    }
    if ( !_refusal.empty() ) {
        const std::string refusal = _refusal;
        _refusal.clear();
        _plugin->sendMessage(Message::eMessageError, "", refusal);
    }

    return trapped;
}

// The keys 4, 6, 8 and 2 of the keypad move the selected points by a pixel of the image, or by 10 with shift, in one edit
// block. false if the key is another one, or if there is nothing to move: it is left to the host.
bool
GridWarpInteract::nudge(double time,
                        int keySymbol)
{
    OfxPointD delta = {0., 0.};
    switch (keySymbol) {
    case kOfxKey_KP_4:
    case kOfxKey_KP_Left: // without Num Lock
        delta.x = -1.;
        break;
    case kOfxKey_KP_6:
    case kOfxKey_KP_Right:
        delta.x = 1.;
        break;
    case kOfxKey_KP_8:
    case kOfxKey_KP_Up:
        delta.y = 1.;
        break;
    case kOfxKey_KP_2:
    case kOfxKey_KP_Down:
        delta.y = -1.;
        break;
    default:

        return false;
    }
    if ( (_state != eStateIdle) || (_plugin->getTool() != eToolEdit) ) {
        return false;
    }
    const double pixels = _plugin->isShiftDown() ? 10. : 1.;
    delta.x *= pixels * _plugin->getProjectPixelAspectRatio(); // canonical coordinates
    delta.y *= pixels;
    const GridWarpOverlay::Layer* layers = _plugin->overlayLayers(time, /*reread=*/ true);
    Selection edited[2];
    Grid grids[2];
    bool any = false;
    for (int g = 0; g < 2; ++g) {
        const Selection& selection = _plugin->overlaySelection()[g];
        if ( layers[g].editable && ( std::find(selection.begin(), selection.end(), true) != selection.end() ) ) {
            any = true;
            edited[g] = selection;
            grids[g] = GridWarpOverlay::dragPoints(layers[g], selection, delta);
        }
    }
    if (any) {
        _plugin->setOverlayEdit(time, _plugin->getLayout(time), grids, edited, GridWarpOverlay::eHandlePoint);
        _plugin->redrawOverlays();
    }

    return any;
}

bool
GridWarpInteract::keyRepeat(const KeyArgs &args)
{
    return nudge(args.time, args.keySymbol);
}

// Escape cancels a drag or a marquee, else clears the selection
bool
GridWarpInteract::keyDown(const KeyArgs &args)
{
    if (args.keySymbol != kOfxKey_Escape) {
        return nudge(args.time, args.keySymbol); // modifiers are not caught
    }
    if (_state != eStateIdle) {
        cancel();

        return true;
    }
    const Selection* selection = _plugin->overlaySelection();
    const auto any = [](const Selection& s) { return std::find(s.begin(), s.end(), true) != s.end(); };
    if ( !any(selection[0]) && !any(selection[1]) ) {
        return false;
    }
    _plugin->clearOverlaySelection();
    _plugin->redrawOverlays();

    return true;
}

// the host may never send the pen up of a drag
void
GridWarpInteract::loseFocus(const FocusArgs & /*args*/)
{
    if (_state != eStateIdle) {
        cancel();
    } else if ( _hover.valid() || _hoverLine.valid() || (_hoverBox != GridWarpOverlay::eBoxHandleNone) ) {
        _hover = _hoverOther = Hit(); // the pen is no longer there
        _hoverBox = GridWarpOverlay::eBoxHandleNone;
        _hoverLine = LineHit();
        _plugin->redrawOverlays();
    }
}

class GridWarpOverlayDescriptor
    : public DefaultEffectOverlayDescriptorV2<GridWarpOverlayDescriptor, GridWarpInteract>
{
};

mDeclarePluginFactory(GridWarpPluginFactory, {ofxsThreadSuiteCheck();}, {});

void
GridWarpPluginFactory::describe(ImageEffectDescriptor &desc)
{
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

    desc.addSupportedContext(eContextGeneral);
    desc.addSupportedContext(eContextTransition);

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
    desc.setChannelSelector(ePixelComponentNone); // our own channel selector (the process checkboxes)
#endif

    ofxsSetOverlayInteractDescriptorV2(desc, new GridWarpOverlayDescriptor); // V2, and V1 with OpenGL (hasOpenGLDraw)
}

// an image input clip, of the components that the render reads
static ClipDescriptor*
defineImageClip(ImageEffectDescriptor &desc,
                const char* name,
                bool optional)
{
    ClipDescriptor* clip = desc.defineClip(name);
    clip->addSupportedComponent(ePixelComponentRGBA);
    clip->addSupportedComponent(ePixelComponentRGB);
    clip->addSupportedComponent(ePixelComponentAlpha);
    clip->setTemporalClipAccess(false);
    clip->setSupportsTiles(kSupportsTiles);
    clip->setIsMask(false);
    clip->setOptional(optional);

    return clip;
}

static void
defineBoolean(ImageEffectDescriptor &desc,
              PageParamDescriptor* page,
              GroupParamDescriptor* group,
              const std::string& name,
              const char* label,
              const char* hint,
              bool def,
              bool animates = true,
              bool evaluateOnChange = true)
{
    BooleanParamDescriptor* param = desc.defineBooleanParam(name);
    param->setLabel(label);
    param->setHint(hint);
    param->setDefault(def);
    param->setAnimates(animates);
    param->setEvaluateOnChange(evaluateOnChange);
    if (group) {
        param->setParent(*group);
    }
    if (page) {
        page->addChild(*param);
    }
}

// One grid's group: its pool of points (a closed, secret group of secret params), Visible, Locked, Resize to Image, Set
// Key and Delete Key
static void
describeGrid(ImageEffectDescriptor &desc,
             PageParamDescriptor* page,
             int grid,
             bool visible)
{
    GroupParamDescriptor* group = desc.defineGroupParam( (grid == eGridSource) ? kParamSourceGroup : kParamDestinationGroup );
    group->setLabel( (grid == eGridSource) ? kParamSourceGroupLabel : kParamDestinationGroupLabel );
    group->setOpen(true);
    if (page) {
        page->addChild(*group);
    }
    {
        GroupParamDescriptor* points = desc.defineGroupParam(gridParamName(grid, "Points"));
        points->setLabel( std::string( (grid == eGridSource) ? kParamSourceGroupLabel : kParamDestinationGroupLabel ) + kParamPointsGroupLabelSuffix );
        points->setOpen(false);
        points->setIsSecret(true); // but enabled, as the points
        points->setParent(*group);
        if (page) {
            page->addChild(*points);
        }
        // the default grid: kGridDefault x kGridDefault points over the project (normalised coordinates)
        const double spacing = 1. / (kGridDefault - 1);
        for (int k = 0; k < kSlotCount; ++k) {
            const bool used = k < kGridDefault * kGridDefault;
            const int i = k % kGridDefault, j = k / kGridDefault;
            const OfxPointD defaults[ePointParamCount] = {
                {used ? i * spacing : 0., used ? j * spacing : 0.},
                {0., used ? spacing / 3. : 0.},
                {0., used ? -spacing / 3. : 0.},
                {used ? spacing / 3. : 0., 0.},
                {used ? -spacing / 3. : 0., 0.},
            };
            for (int p = 0; p < ePointParamCount; ++p) {
                Double2DParamDescriptor* param = desc.defineDouble2DParam( pointParamName(grid, p, k) );
                param->setLabel( pointParamName(grid, p, k) );
                param->setDoubleType( (p == ePointP) ? eDoubleTypeXYAbsolute : eDoubleTypeXY );
                ofxsSetDefaultCoordinateSystemNormalised(*param);
                param->setDefault(defaults[p].x, defaults[p].y);
                param->setRange(-DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX);
                param->setDisplayRange(-10000, -10000, 10000, 10000);
                param->setAnimates(true);
                param->setIsSecret(true); // but enabled: the host's curve editor may refuse to edit a disabled param
                param->setInterpType(eInterpTypeLinear); // a host without it for 2D params takes its default
                param->setParent(*points);
                if (page) {
                    page->addChild(*param);
                }
            }
        }
    }
    defineBoolean(desc, page, group, gridParamName(grid, kParamVisibleSuffix), kParamVisibleLabel, kParamVisibleHint,
                  /*def=*/ visible, /*animates=*/ false, /*evaluateOnChange=*/ false);
    defineBoolean(desc, page, group, gridParamName(grid, kParamLockedSuffix), kParamLockedLabel, kParamLockedHint,
                  /*def=*/ false, /*animates=*/ false, /*evaluateOnChange=*/ false);
    const char* const buttons[3][3] = {
        {kParamResizeSuffix, kParamResizeLabel, kParamResizeHint},
        {kParamSetKeySuffix, kParamSetKeyLabel, kParamSetKeyHint},
        {kParamDeleteKeySuffix, kParamDeleteKeyLabel, kParamDeleteKeyHint},
    };
    for (const auto& button : buttons) {
        PushButtonParamDescriptor* param = desc.definePushButtonParam( gridParamName(grid, button[0]) );
        param->setLabel(button[1]);
        param->setHint(button[2]);
        param->setParent(*group);
        if (page) {
            page->addChild(*param);
        }
    }
}

// One grid's transform: Translate, Rotate, Scale, Skew X, Skew Y, Skew Order and Center (SupportExt's transform
// labels, with the grid's prefix; the hints of Translate, Rotate, Scale and Skew X are the grid's own), Invert and the
// extra matrix
static void
describeTransform(ImageEffectDescriptor &desc,
                  PageParamDescriptor* page,
                  int grid)
{
    GroupParamDescriptor* group = desc.defineGroupParam( gridParamName(grid, kParamTransformGroupSuffix) );
    group->setLabel( std::string( (grid == eGridSource) ? "Source" : "Destination" ) + kParamTransformGroupLabelSuffix );
    group->setOpen(false);
    if (page) {
        page->addChild(*group);
    }
    auto add = [&](ParamDescriptor* param) {
        param->setParent(*group);
        if (page) {
            page->addChild(*param);
        }
    };
    {
        Double2DParamDescriptor* param = desc.defineDouble2DParam( gridParamName(grid, kParamTranslateSuffix) );
        param->setLabel(kParamTransformTranslateLabel);
        param->setHint(kParamGridTranslateHint kParamTransformHintSuffix);
        param->setDoubleType(eDoubleTypeXY);
        param->setDefault(0., 0.);
        param->setRange(-DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX);
        param->setDisplayRange(-10000, -10000, 10000, 10000);
        add(param);
    }
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam( gridParamName(grid, kParamRotateSuffix) );
        param->setLabel(kParamTransformRotateLabel);
        param->setHint(kParamGridRotateHint);
        param->setDoubleType(eDoubleTypeAngle);
        param->setDefault(0.);
        param->setRange(-DBL_MAX, DBL_MAX);
        param->setDisplayRange(-180., 180.);
        add(param);
    }
    {
        Double2DParamDescriptor* param = desc.defineDouble2DParam( gridParamName(grid, kParamScaleSuffix) );
        param->setLabel(kParamTransformScaleLabel);
        param->setHint(kParamGridScaleHint);
        param->setDoubleType(eDoubleTypeScale);
        param->setDefault(1., 1.);
        param->setRange(-DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX);
        param->setDisplayRange(0.1, 0.1, 10., 10.);
        add(param);
    }
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam( gridParamName(grid, kParamSkewXSuffix) );
        param->setLabel(kParamTransformSkewXLabel);
        param->setHint(kParamGridSkewXHint);
        param->setDefault(0.);
        param->setRange(-DBL_MAX, DBL_MAX);
        param->setDisplayRange(-1., 1.);
        add(param);
    }
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam( gridParamName(grid, kParamSkewYSuffix) );
        param->setLabel(kParamTransformSkewYLabel);
        param->setHint(kParamTransformSkewYHint);
        param->setDefault(0.);
        param->setRange(-DBL_MAX, DBL_MAX);
        param->setDisplayRange(-1., 1.);
        add(param);
    }
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam( gridParamName(grid, kParamSkewOrderSuffix) );
        param->setLabel(kParamTransformSkewOrderLabel);
        param->setHint(kParamTransformSkewOrderHint);
        param->appendOption("XY");
        param->appendOption("YX");
        param->setDefault(0);
        param->setAnimates(true);
        add(param);
    }
    {
        Double2DParamDescriptor* param = desc.defineDouble2DParam( gridParamName(grid, kParamCenterSuffix) );
        param->setLabel(kParamTransformCenterLabel);
        param->setHint(kParamTransformCenterHint);
        param->setDoubleType(eDoubleTypeXYAbsolute);
        ofxsSetDefaultCoordinateSystemNormalised(*param);
        param->setDefault(0.5, 0.5); // the centre of the format
        param->setRange(-DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX);
        param->setDisplayRange(-10000, -10000, 10000, 10000);
        add(param);
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam( gridParamName(grid, kParamInvertSuffix) );
        param->setLabel(kParamInvertLabel);
        param->setHint(kParamInvertHint);
        param->setDefault(false);
        param->setAnimates(true);
        add(param);
    }
    for (int r = 0; r < 3; ++r) {
        Double3DParamDescriptor* param = desc.defineDouble3DParam( gridParamName(grid, kParamMatrixSuffix) + std::to_string(r + 1) );
        param->setLabel( (r == 0) ? kParamMatrixLabel : "" );
        param->setHint(kParamMatrixHint);
        param->setDefault( (r == 0) ? 1. : 0., (r == 1) ? 1. : 0., (r == 2) ? 1. : 0. );
        param->setRange(-DBL_MAX, -DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX);
        param->setDisplayRange(-10., -10., -10., 10., 10., 10.);
        add(param);
    }
}

#ifdef OFX_EXTENSIONS_NATRON
// Natron shows these params above the viewer too, in two rows: the tools, then Ripple and what the viewer shows. They stay in the
// panel, which is where the other hosts have them. A row ends with a button, as Natron loses the label of the last param
// of a row. Natron 2.5 repeats the first param of the list instead of showing the others: it gets that one alone.
static void
describeViewerToolbar(ImageEffectDescriptor &desc,
                      bool transition)
{
    struct Item
    {
        std::string name;
        const char* label; // empty for a button, which shows its own
        int layout; // what follows it
    };
    constexpr int kNext = kNatronOfxParamPropInViewerContextLayoutHintNormal;
    constexpr int kDivider = kNatronOfxParamPropInViewerContextLayoutHintNormalDivider;
    constexpr int kNewLine = kNatronOfxParamPropInViewerContextLayoutHintAddNewLine;
    std::vector<Item> items = {
        {kParamTool, kParamToolLabel, kDivider},
        {kParamAutoKey, kParamAutoKeyLabel, kNext},
        {kParamLabelPoints, kParamLabelPointsLabel, kNext},
        {kParamTransformHandle, kParamTransformHandleLabel, kDivider},
        {kParamDivisions, kParamDivisionsLabel, kNext},
        {kParamSubdivideColumns, "", kNext},
        {kParamSubdivideRows, "", kNext},
        {kParamSubdivideBoth, "", kNewLine},
    };
    const std::vector<Item> ripple = {
        {kParamRipple, kParamRippleLabel, kNext},
        {kParamRippleRange, kParamRippleRangeLabel, kNext},
        {kParamRippleFrom, "From", kNext},
        {kParamRippleTo, "To", kDivider},
    };
    items.insert( items.end(), ripple.begin(), ripple.end() );
    if (!transition) {
        items.push_back( {kParamOutput, kParamOutputLabel, kNext} );
        items.push_back( {kParamAutoVisible, kParamAutoVisibleLabel, kDivider} );
    }
    items.push_back( {gridParamName(eGridSource, kParamVisibleSuffix), "Source Visible", kNext} );
    items.push_back( {gridParamName(eGridSource, kParamLockedSuffix), "Locked", kDivider} );
    items.push_back( {gridParamName(eGridDestination, kParamVisibleSuffix), "Destination Visible", kNext} );
    items.push_back( {gridParamName(eGridDestination, kParamLockedSuffix), "Locked", kNext} );
    const ImageEffectHostDescription& host = *getImageEffectHostDescription();
    if ( (host.versionMajor < 2) || ( (host.versionMajor == 2) && (host.versionMinor < 6) ) ) {
        items.resize(1);
    }
    for (const Item& item : items) {
        ParamDescriptor* param = desc.getParamDescriptor(item.name);
        assert(param);
        param->setInViewportLabel(item.label);
        param->getPropertySet().propSetInt(kNatronOfxParamPropInViewerContextLayoutHint, item.layout, false);
        param->getPropertySet().propSetInt(kNatronOfxParamPropInViewerContextLayoutPadWidth, 10, false);
        desc.addInViewportParam(item.name);
    }
}
#endif

void
GridWarpPluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                         ContextEnum context)
{
    const bool transition = (context == eContextTransition);
    if (transition) {
        // the transition context's mandated param (kOfxImageEffectTransitionParamName), as in Dissolve
        desc.defineDoubleParam(kOfxImageEffectTransitionParamName);
    }
    defineImageClip(desc, transition ? kOfxImageEffectTransitionSourceFromClipName : kClipSource, /*optional=*/ false);
    defineImageClip(desc, transition ? kOfxImageEffectTransitionSourceToClipName : kClipDestination, /*optional=*/ !transition);
    if (!transition) {
        defineImageClip(desc, kClipBackground, /*optional=*/ true);
        ClipDescriptor* maskClip = desc.defineClip(kClipMask);
        maskClip->addSupportedComponent(ePixelComponentRGBA);
        maskClip->addSupportedComponent(ePixelComponentRGB);
        maskClip->addSupportedComponent(ePixelComponentAlpha);
        maskClip->setTemporalClipAccess(false);
        maskClip->setOptional(true);
        maskClip->setSupportsTiles(kSupportsTiles);
        maskClip->setIsMask(true);
    }
    ClipDescriptor* dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
    dstClip->addSupportedComponent(ePixelComponentAlpha);
    dstClip->setSupportsTiles(kSupportsTiles);

    PageParamDescriptor* page = desc.definePageParam("Controls");

    // the parameters in the order of the reference's knobs (tests/nuke/test_param_order.py)
    // channels
    defineBoolean(desc, page, nullptr, kNatronOfxParamProcessR, kNatronOfxParamProcessRLabel, kNatronOfxParamProcessRHint, true);
    defineBoolean(desc, page, nullptr, kNatronOfxParamProcessG, kNatronOfxParamProcessGLabel, kNatronOfxParamProcessGHint, true);
    defineBoolean(desc, page, nullptr, kNatronOfxParamProcessB, kNatronOfxParamProcessBLabel, kNatronOfxParamProcessBHint, true);
    defineBoolean(desc, page, nullptr, kNatronOfxParamProcessA, kNatronOfxParamProcessALabel, kNatronOfxParamProcessAHint, true);
    // the mask
    if (!transition) {
        {
            ChoiceParamDescriptor* param =
                MultiPlane::Factory::describeInContextAddInputChannelChoice(desc, page, kParamMaskChannelMask, kParamMaskChannelMaskLabel,
                                                                            kParamMaskChannelMaskHint, /*inputName=*/ "Mask",
                                                                            MultiPlane::InputChannelMenu::eFixed);
            param->setDefault(kParamMaskChannelMaskDefault);
        }
        MultiPlane::Factory::describeInContextAddInputChannelChoice(desc, page, kParamMaskChannelInput, kParamMaskChannelInputLabel,
                                                                    kParamMaskChannelInputHint, /*inputName=*/ "Source",
                                                                    MultiPlane::InputChannelMenu::eFixed);
        // Mask (on hosts where the mask clip always looks connected), Invert Mask and Fringe
        ofxsMaskDescribeParams(desc, page, /*maskFringe=*/ true);
    }
    // the size of the grids
    {
        IntParamDescriptor* param = desc.defineIntParam(kParamDivisions);
        param->setLabel(kParamDivisionsLabel);
        param->setHint(kParamDivisionsHint);
        param->setRange(3, 20);
        param->setDisplayRange(3, 20);
        param->setDefault(kGridDefault);
        param->setAnimates(false);
        param->setEvaluateOnChange(false);
        if (page) {
            page->addChild(*param);
        }
    }
    // the grids
    // Visible by default: the grids that go with the default Output (Source Warped), or both in a transition (a morph)
    describeGrid(desc, page, eGridSource, /*visible=*/ transition);
    describeGrid(desc, page, eGridDestination, /*visible=*/ true);
    // Settings
    if (!transition) {
        {
            ChoiceParamDescriptor* param = desc.defineChoiceParamByID(kParamOutput, eChoiceAnimationYes);
            param->setLabel(kParamOutputLabel);
            param->setHint(kParamOutputHint);
            assert(param->getNOptions() == eOutputSource);
            param->appendOption(kParamOutputOptionSource);
            assert(param->getNOptions() == eOutputSourceWarped);
            param->appendOption(kParamOutputOptionSourceWarped);
            assert(param->getNOptions() == eOutputDestination);
            param->appendOption(kParamOutputOptionDestination);
            assert(param->getNOptions() == eOutputDestinationWarped);
            param->appendOption(kParamOutputOptionDestinationWarped);
            assert(param->getNOptions() == eOutputMorph);
            param->appendOption(kParamOutputOptionMorph);
            param->setDefault(eOutputSourceWarped);
            if (page) {
                page->addChild(*param);
            }
        }
        // Warp and Mix, displayed 0 to 1: Warp is not bounded (a value outside extrapolates the grids), Mix is (a dissolve)
        const char* names[2] = {kParamWarp, kParamMorphMix};
        const char* labels[2] = {kParamWarpLabel, kParamMorphMixLabel};
        const char* hints[2] = {kParamWarpHint, kParamMorphMixHint};
        const double defaults[2] = {1., 0.};
        for (int i = 0; i < 2; ++i) {
            DoubleParamDescriptor* param = desc.defineDoubleParam(names[i]);
            param->setLabel(labels[i]);
            param->setHint(hints[i]);
            if (i == 0) {
                param->setRange(-DBL_MAX, DBL_MAX);
            } else {
                param->setRange(0., 1.);
            }
            param->setDisplayRange(0., 1.);
            param->setDefault(defaults[i]);
            if (page) {
                page->addChild(*param);
            }
        }
    }
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParamByID(kParamBackground, eChoiceAnimationYes);
        param->setLabel(kParamBackgroundLabel);
        param->setHint(kParamBackgroundHint);
        assert(param->getNOptions() == eGridWarpBackgroundBlack);
        param->appendOption(kParamBackgroundOptionBlack);
        assert(param->getNOptions() == eGridWarpBackgroundSource);
        param->appendOption(kParamBackgroundOptionSource);
        assert(param->getNOptions() == eGridWarpBackgroundDestination);
        param->appendOption(kParamBackgroundOptionDestination);
        if (!transition) {
            assert(param->getNOptions() == eGridWarpBackgroundBackground);
            param->appendOption(kParamBackgroundOptionBackground);
        }
        param->setDefault(eGridWarpBackgroundSource);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamBackgroundMix);
        param->setLabel(kParamBackgroundMixLabel);
        param->setHint(kParamBackgroundMixHint);
        param->setRange(0., 1.);
        param->setDisplayRange(0., 1.);
        param->setDefault(0.);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParamByID(kParamBBox, eChoiceAnimationYes);
        param->setLabel(kParamBBoxLabel);
        param->setHint(kParamBBoxHint);
        assert(param->getNOptions() == eBBoxUnion);
        param->appendOption(kParamBBoxOptionUnion);
        assert(param->getNOptions() == eBBoxFormat);
        param->appendOption(kParamBBoxOptionFormat);
        param->setDefault(eBBoxUnion);
        if (page) {
            page->addChild(*param);
        }
    }
    // the transforms
    describeTransform(desc, page, eGridSource);
    defineBoolean(desc, page, nullptr, kParamUseSourceTransform, kParamUseSourceTransformLabel, kParamUseSourceTransformHint, true);
    describeTransform(desc, page, eGridDestination);
    // Render
    {
        IntParamDescriptor* param = desc.defineIntParam(kParamSubmeshResolution);
        param->setLabel(kParamSubmeshResolutionLabel);
        param->setHint(kParamSubmeshResolutionHint);
        param->setRange(1, kSubmeshResolutionMax);
        param->setDisplayRange(1, kSubmeshResolutionMax);
        param->setDefault(10);
        if (page) {
            page->addChild(*param);
        }
    }
    // Filter, Clamp, Deringing and Black Outside (the new plug-ins' Clamp, FilterClampEnum), with the sinc filters
    // Black Outside off by default: the edge pixels repeat outside the Source, as in IDistort, STMap 3 and the
    // tests/nuke reference renders
    ofxsFilterDescribeParamsInterpolate2D(desc, page, /*blackOutsideDefault=*/ false, eFilterSetSinc,
                                          FilterClampEnum::eFilterClampNegative);
    // the edits in the viewer
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamTool);
        param->setLabel(kParamToolLabel);
        param->setHint(kParamToolHint);
        assert(param->getNOptions() == eToolEdit);
        param->appendOption(kParamToolOptionEdit);
        assert(param->getNOptions() == eToolInsert);
        param->appendOption(kParamToolOptionInsert);
        assert(param->getNOptions() == eToolDelete);
        param->appendOption(kParamToolOptionDelete);
        assert(param->getNOptions() == eToolBoundary);
        param->appendOption(kParamToolOptionBoundary);
        param->setDefault(eToolEdit);
        param->setAnimates(false);
        param->setEvaluateOnChange(false);
        param->setIsPersistent(false);
        param->setCanUndo(false);
        if (page) {
            page->addChild(*param);
        }
    }
    if (!transition) {
        defineBoolean(desc, page, nullptr, kParamAutoVisible, kParamAutoVisibleLabel, kParamAutoVisibleHint,
                      /*def=*/ true, /*animates=*/ false, /*evaluateOnChange=*/ false);
    }
    {
        const char* const buttons[3][3] = {
            {kParamSubdivideColumns, kParamSubdivideColumnsLabel, kParamSubdivideColumnsHint},
            {kParamSubdivideRows, kParamSubdivideRowsLabel, kParamSubdivideRowsHint},
            {kParamSubdivideBoth, kParamSubdivideBothLabel, kParamSubdivideBothHint},
        };
        for (const auto& button : buttons) {
            PushButtonParamDescriptor* param = desc.definePushButtonParam(button[0]);
            param->setLabel(button[1]);
            param->setHint(button[2]);
            if (page) {
                page->addChild(*param);
            }
        }
    }
    defineBoolean(desc, page, nullptr, kParamAutoKey, kParamAutoKeyLabel, kParamAutoKeyHint,
                  /*def=*/ true, /*animates=*/ false, /*evaluateOnChange=*/ false);
    defineBoolean(desc, page, nullptr, kParamRipple, kParamRippleLabel, kParamRippleHint,
                  /*def=*/ false, /*animates=*/ false, /*evaluateOnChange=*/ false);
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamRippleRange);
        param->setLabel(kParamRippleRangeLabel);
        param->setHint(kParamRippleRangeHint);
        assert(param->getNOptions() == eRippleRangeAll);
        param->appendOption(kParamRippleRangeOptionAll);
        assert(param->getNOptions() == eRippleRangeFromStart);
        param->appendOption(kParamRippleRangeOptionFromStart);
        assert(param->getNOptions() == eRippleRangeToEnd);
        param->appendOption(kParamRippleRangeOptionToEnd);
        assert(param->getNOptions() == eRippleRangeRange);
        param->appendOption(kParamRippleRangeOptionRange);
        param->setDefault(eRippleRangeAll);
        param->setAnimates(false);
        param->setEvaluateOnChange(false);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        const char* const frames[2][3] = {
            {kParamRippleFrom, kParamRippleFromLabel, kParamRippleFromHint},
            {kParamRippleTo, kParamRippleToLabel, kParamRippleToHint},
        };
        for (const auto& frame : frames) {
            IntParamDescriptor* param = desc.defineIntParam(frame[0]);
            param->setLabel(frame[1]);
            param->setHint(frame[2]);
            param->setRange(INT_MIN, INT_MAX);
            param->setDisplayRange(0, 100);
            param->setDefault(0);
            param->setAnimates(false);
            param->setEvaluateOnChange(false);
            if (page) {
                page->addChild(*param);
            }
        }
    }
    defineBoolean(desc, page, nullptr, kParamLabelPoints, kParamLabelPointsLabel, kParamLabelPointsHint,
                  /*def=*/ false, /*animates=*/ false, /*evaluateOnChange=*/ false);
    defineBoolean(desc, page, nullptr, kParamTransformHandle, kParamTransformHandleLabel, kParamTransformHandleHint,
                  /*def=*/ true, /*animates=*/ false, /*evaluateOnChange=*/ false);
    // Options: the colours of the grids in the viewer
    {
        const char* names[2] = {kParamSourceColor, kParamDestinationColor};
        const char* labels[2] = {kParamSourceColorLabel, kParamDestinationColorLabel};
        const char* hints[2] = {kParamSourceColorHint, kParamDestinationColorHint};
        const double defaults[2][3] = { {1., 2. / 3., 2. / 3.}, {2. / 3., 2. / 3., 1.} };
        for (int i = 0; i < 2; ++i) {
            RGBParamDescriptor* param = desc.defineRGBParam(names[i]);
            param->setLabel(labels[i]);
            param->setHint(hints[i]);
            param->setDefault(defaults[i][0], defaults[i][1], defaults[i][2]);
            param->setAnimates(false);
            param->setEvaluateOnChange(false);
            if (page) {
                page->addChild(*param);
            }
        }
    }
    hiDPIDescribeParams(desc, nullptr, page);
#ifdef OFX_EXTENSIONS_NATRON
    if (getImageEffectHostDescription()->isNatron) {
        describeViewerToolbar(desc, transition);
    }
    // the host's selection rectangle selects the points (ofxNatron.h, extension 7): only on Natron, as other hosts
    // would show or save this param
    if (getImageEffectHostDescription()->isNatron) {
        IntParamDescriptor* param = desc.defineIntParam(kNatronOfxParamSelectionRectangleState);
        param->setDefault(0);
        param->setRange(0, 2);
        param->setDisplayRange(0, 2);
        param->setIsSecret(true);
        param->setAnimates(false);
        param->setEvaluateOnChange(false);
        param->setIsPersistent(false);
        param->setCanUndo(false);
        if (page) {
            page->addChild(*param);
        }
    }
#endif
    {
        for (const char* name : {kParamGridColumns, kParamGridRows, kParamGridDivisions}) {
            IntParamDescriptor* param = desc.defineIntParam(name);
            param->setLabel(name);
            param->setRange(2, kGridMax);
            param->setDefault(kGridDefault);
            param->setAnimates(false);
            param->setIsSecretAndDisabled(true);
            if (page) {
                page->addChild(*param);
            }
        }
    }
    {
        StringParamDescriptor* param = desc.defineStringParam(kParamGridLayout);
        param->setLabel(kParamGridLayout);
        param->setStringType(eStringTypeSingleLine);
        param->setAnimates(false);
        param->setIsSecretAndDisabled(true);
        if (page) {
            page->addChild(*param);
        }
    }
    for (int g = 0; g < 2; ++g) {
        const char* const suffixes[2] = {kParamFitBottomLeftSuffix, kParamFitTopRightSuffix};
        for (int corner = 0; corner < 2; ++corner) {
            // the default: the project, as for the points
            Double2DParamDescriptor* param = desc.defineDouble2DParam( gridParamName(g, suffixes[corner]) );
            param->setLabel( gridParamName(g, suffixes[corner]) );
            param->setDoubleType(eDoubleTypeXYAbsolute);
            ofxsSetDefaultCoordinateSystemNormalised(*param);
            param->setDefault(corner, corner);
            param->setRange(-DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX);
            param->setDisplayRange(-10000, -10000, 10000, 10000);
            param->setAnimates(false);
            param->setEvaluateOnChange(false);
            param->setIsSecretAndDisabled(true);
            if (page) {
                page->addChild(*param);
            }
        }
    }
} // GridWarpPluginFactory::describeInContext

ImageEffect*
GridWarpPluginFactory::createInstance(OfxImageEffectHandle handle,
                                      ContextEnum /*context*/)
{
    return new GridWarpPlugin(handle);
}

static GridWarpPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
