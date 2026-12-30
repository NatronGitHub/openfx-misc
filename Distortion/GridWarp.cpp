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
 */

#include <algorithm>
#include <cassert>
#include <cfloat> // DBL_MAX
#include <cmath>
#include <cstdlib> // std::strtoul
#include <memory>
#include <string>
#include <vector>

#include "ofxsImageEffect.h"
#include "ofxsCoords.h"
#include "ofxsFilter.h"
#include "ofxsMacros.h"
#include "ofxsMaskFromInput.h"
#include "ofxsMaskMix.h"
#include "ofxsMatrix2D.h"
#include "ofxsParamHelpers.h"
#include "ofxsThreadSuite.h"
#include "ofxsTransformInteract.h"
#ifdef OFX_EXTENSIONS_NATRON
#include "ofxNatron.h"
#endif

#include "GridWarpMesh.h"
#include "GridWarpRender.h"

using namespace OFX;
using GridWarpMesh::Grid;
using GridWarpMesh::GridPoint;
using GridWarpMesh::Lattice;
using GridWarpMesh::Point;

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
    "Until the viewer controls exist, the points are set by scripts: they are hidden parameters. A grid has " \
    "gridColumns x gridRows points (2 to 24 each). Its point k, k = row x gridColumns + column, counted from the " \
    "bottom-left point (row 0, column 0) along the bottom row first, has its position in source_p " \
    "followed by k (source_p7 for point 7; destination_p7 in the destination grid), in canonical coordinates, and its " \
    "north, south, east and west tangent offsets from the position in source_n7, source_s7, source_e7, source_w7.\n" \
    "\"Resize to Image\" sets a grid to a regular grid over the Source's format (the destination grid over the " \
    "Destination's, if it is connected). As long as no point was edited, both grids are set over the Source's format " \
    "when the Source is connected and when Divisions changes."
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
constexpr int kGridDefault = 5; // the default grid: 5 x 5 points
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
#define kParamVisibleHint "Show this grid in the viewer."
#define kParamLockedSuffix "Locked"
#define kParamLockedLabel "Locked"
#define kParamLockedHint "Lock this grid against edits in the viewer."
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
// the transform's own hints (SupportExt's mention viewer handles, which GridWarp doesn't have yet)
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
#define kParamDivisionsHint "The number of points along each side of both grids. While no point was edited, a change rebuilds both grids over the format of the Source. Once a point was edited (by a script too), Divisions has no effect."
#define kParamGridColumns "gridColumns"
#define kParamGridRows "gridRows"
#define kParamGridsManuallyMoved "gridsManuallyMoved"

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

// The grid params ask the host for linear key interpolation (kOfxParamInterpType). The OFX headers define the
// property for 1D params; a host that doesn't know it (most, for 2D params) refuses it, and its failure is ignored:
// the keys then take the host's default interpolation. The one place to switch to the Support library's setter once
// the openfx submodule has it for every dimension.
void
setLinearInterpolation(ParamDescriptor& param)
{
    param.getPropertySet().propSetString(kOfxParamInterpType, kOfxParamInterpTypeLinear, 0, /*throwOnFailure=*/ false);
}

////////////////////////////////////////////////////////////////////////////////

class GridWarpPlugin
    : public ImageEffect
{
public:
    GridWarpPlugin(OfxImageEffectHandle handle);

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
    // the grid in canonical coordinates, moved by its transform
    Grid getTransformedGrid(int grid, double time) const;
    void getGeometry(double time, const OfxPointD& renderScale, Geometry* geo) const;
    int getSubmeshResolution(double time) const;
    bool processesAllChannels(double time) const;
    Image* fetchCheckedImage(Clip* clip, const RenderArguments& args, BitDepthEnum depth, PixelComponentEnum components);
    GridWarpBackgroundEnum getBackground(double time) const;
    Clip* backgroundClip(GridWarpBackgroundEnum background) const;
    void setGrid(int grid, const Grid& g, double time);
    Grid regularGrid(const Clip* clip, double time) const;
    void resizeGridToImage(int grid, Clip* clip, double time);
    bool isGridPointEdit(const std::string& paramName, double time) const;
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
    Double2DParam* _points[2][ePointParamCount][kGridMax * kGridMax] = {};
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
    BooleanParam* _gridsManuallyMoved = nullptr;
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
            for (int k = 0; k < kGridMax * kGridMax; ++k) {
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
    _gridsManuallyMoved = fetchBooleanParam(kParamGridsManuallyMoved);

    // last (setValue may send instanceChanged): on hosts that ignore normalised defaults, the default grids and
    // centres to canonical coordinates
    for (int g = 0; g < 2; ++g) {
        for (int k = 0; k < kGridMax * kGridMax; ++k) {
            ofxsDenormaliseUntouchedDefault(*this, *_points[g][ePointP][k], /*isPosition=*/ true);
            for (int p = ePointN; p < ePointParamCount; ++p) {
                ofxsDenormaliseUntouchedDefault(*this, *_points[g][p][k], /*isPosition=*/ false);
            }
        }
        ofxsDenormaliseUntouchedDefault(*this, *_transform[g].center, /*isPosition=*/ true);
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
    Grid g;
    g.cols = (std::max)( 2, (std::min)(_gridColumns->getValueAtTime(time), kGridMax) );
    g.rows = (std::max)( 2, (std::min)(_gridRows->getValueAtTime(time), kGridMax) );
    g.pts.resize(static_cast<size_t>(g.cols) * g.rows);
    for (size_t k = 0; k < g.pts.size(); ++k) {
        GridPoint& gp = g.pts[k];
        Point* dst[ePointParamCount] = {&gp.p, &gp.n, &gp.s, &gp.e, &gp.w};
        for (int p = 0; p < ePointParamCount; ++p) {
            _points[grid][p][k]->getValueAtTime(time, dst[p]->x, dst[p]->y);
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

Grid
GridWarpPlugin::getTransformedGrid(int grid,
                                   double time) const
{
    const int transformGrid = ( (grid == eGridDestination) && _useSourceTransform->getValueAtTime(time) ) ? eGridSource : grid;

    return GridWarpMesh::transformed( getGrid(grid, time), getGridTransform(transformGrid, time) );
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
                        double time)
{
    for (size_t k = 0; k < g.pts.size() && k < static_cast<size_t>(kGridMax * kGridMax); ++k) {
        const GridPoint& gp = g.pts[k];
        const Point* src[ePointParamCount] = {&gp.p, &gp.n, &gp.s, &gp.e, &gp.w};
        for (int p = 0; p < ePointParamCount; ++p) {
            Double2DParam* param = _points[grid][p][k];
            if (param->getNumKeys() > 0) {
                param->setValueAtTime(time, src[p]->x, src[p]->y);
            } else {
                param->setValue(src[p]->x, src[p]->y);
            }
        }
    }
}

// a regular grid over the format of clip (of the project, if it is not connected)
Grid
GridWarpPlugin::regularGrid(const Clip* clip,
                            double time) const
{
    const int cols = (std::max)( 2, (std::min)(_gridColumns->getValueAtTime(time), kGridMax) );
    const int rows = (std::max)( 2, (std::min)(_gridRows->getValueAtTime(time), kGridMax) );

    return GridWarpMesh::defaultGrid(Coords::clipFormatCanonical(clip, *this), cols, rows);
}

void
GridWarpPlugin::resizeGridToImage(int grid,
                                  Clip* clip,
                                  double time)
{
    setGrid(grid, regularGrid(clip, time), time);
}

// Is the change of this param an edit of a point? A host may report params that didn't change: Natron's Restore Defaults
// reports all of them as user edits, after it gave them their defaults. So a point is edited if it is animated, or not
// where Divisions and a new Source put it (resizeGridToImage() over the Source). The points out of the grid don't count.
bool
GridWarpPlugin::isGridPointEdit(const std::string& paramName,
                                double time) const
{
    constexpr double kTolerance = 1e-3; // in pixels: the host may store floats

    for (int g = 0; g < 2; ++g) {
        for (int p = 0; p < ePointParamCount; ++p) {
            const std::string prefix = pointParamPrefix(g, p);
            if (paramName.compare(0, prefix.size(), prefix) != 0) {
                continue;
            }
            const Grid regular = regularGrid(_srcClip, time);
            const size_t k = std::strtoul(paramName.c_str() + prefix.size(), nullptr, 10);
            if ( k >= regular.pts.size() ) {
                return false;
            }
            const GridPoint& gp = regular.pts[k];
            const Point* values[ePointParamCount] = {&gp.p, &gp.n, &gp.s, &gp.e, &gp.w};
            const OfxPointD v = _points[g][p][k]->getValueAtTime(time);

            return (_points[g][p][k]->getNumKeys() > 0) ||
                   !( (std::fabs(v.x - values[p]->x) <= kTolerance) && (std::fabs(v.y - values[p]->y) <= kTolerance) );
        }
    }

    return false;
}

void
GridWarpPlugin::changedParam(const InstanceChangedArgs &args,
                             const std::string &paramName)
{
    // clear a failed render's error (the convention of ofxsRenderFailsUnless, SupportExt's ofxsParamHelpers.h)
    clearPersistentMessage();
    const double time = args.time;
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
    } else if ( (paramName == kParamDivisions) && (args.reason == eChangeUserEdit) ) {
        // TODO (GridWarp stage 3, #607): resample the edited grids exactly (split the Bézier patches), which keeps the
        // warp. Until then, a new number of divisions rebuilds the grids only while no point was edited.
        if ( !_gridsManuallyMoved->getValue() ) {
            const int n = (std::max)( 2, (std::min)(_divisions->getValue(), kGridMax) );
            _gridColumns->setValue(n);
            _gridRows->setValue(n);
            resizeGridToImage(eGridSource, _srcClip, time);
            resizeGridToImage(eGridDestination, _srcClip, time);
        }
    } else if ( (args.reason == eChangeUserEdit) && !_gridsManuallyMoved->getValue() && isGridPointEdit(paramName, time) ) {
        _gridsManuallyMoved->setValue(true);
    }
}

void
GridWarpPlugin::changedClip(const InstanceChangedArgs &args,
                            const std::string &clipName)
{
    // a new Source, while no point was edited: both grids fitted to its format (as long as the grids are untouched).
    // No edit block, as in changedParam(): the host's undo and redo connect clips too.
    if ( (clipName == _srcClip->name()) && (args.reason == eChangeUserEdit) && _srcClip->isConnected() &&
         !_gridsManuallyMoved->getValue() ) {
        resizeGridToImage(eGridSource, _srcClip, args.time);
        resizeGridToImage(eGridDestination, _srcClip, args.time);
    }
}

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
              bool animates = true)
{
    BooleanParamDescriptor* param = desc.defineBooleanParam(name);
    param->setLabel(label);
    param->setHint(hint);
    param->setDefault(def);
    param->setAnimates(animates);
    if (group) {
        param->setParent(*group);
    }
    if (page) {
        page->addChild(*param);
    }
}

// One grid's group: its pool of points (a closed, secret group of secret params), Visible, Locked and Resize to Image
static void
describeGrid(ImageEffectDescriptor &desc,
             PageParamDescriptor* page,
             int grid)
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
        points->setIsSecretAndDisabled(true);
        points->setParent(*group);
        if (page) {
            page->addChild(*points);
        }
        // the default grid: kGridDefault x kGridDefault points over the project (normalised coordinates)
        const double spacing = 1. / (kGridDefault - 1);
        for (int k = 0; k < kGridMax * kGridMax; ++k) {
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
                param->setIsSecretAndDisabled(true);
                setLinearInterpolation(*param);
                param->setParent(*points);
                if (page) {
                    page->addChild(*param);
                }
            }
        }
    }
    defineBoolean(desc, page, group, gridParamName(grid, kParamVisibleSuffix), kParamVisibleLabel, kParamVisibleHint,
                  /*def=*/ grid == eGridDestination, /*animates=*/ false);
    defineBoolean(desc, page, group, gridParamName(grid, kParamLockedSuffix), kParamLockedLabel, kParamLockedHint,
                  /*def=*/ false, /*animates=*/ false);
    {
        PushButtonParamDescriptor* param = desc.definePushButtonParam( gridParamName(grid, kParamResizeSuffix) );
        param->setLabel(kParamResizeLabel);
        param->setHint(kParamResizeHint);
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
    // the size of the grids, before the points: when a host restores the defaults and reports each param in this order,
    // Divisions fits the grids to the Source first, and the points are where isGridPointEdit() expects them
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
    describeGrid(desc, page, eGridSource);
    describeGrid(desc, page, eGridDestination);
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
    {
        const char* names[2] = {kParamGridColumns, kParamGridRows};
        for (const char* name : names) {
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
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamGridsManuallyMoved);
        param->setLabel(kParamGridsManuallyMoved);
        param->setDefault(false);
        param->setAnimates(false);
        param->setEvaluateOnChange(false);
        param->setIsSecretAndDisabled(true);
        if (page) {
            page->addChild(*param);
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
