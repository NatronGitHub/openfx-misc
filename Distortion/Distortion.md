# LensDistortion, IDistort and STMap: warping an image through a map

## TL;DR

The three plug-ins of `Distortion.cpp` warp the source through a map that gives, for each output pixel, the source
position to read: LensDistortion computes it from a lens model, IDistort adds a displacement in pixels read from a UV
image, and STMap reads a normalised position from a UV image. The source is then filtered over the footprint of the
output pixel at that position, which the derivatives of the map give, so that a map that shrinks the image does not
alias, and an optional blur channel widens the footprint.

## Summary

All three plug-ins render with the same processor. For each output pixel, the first stage finds the source position
and its footprint, the parallelogram that the output pixel covers in the source. LensDistortion evaluates its lens
model there: the model maps undistorted to distorted positions and back, one way in closed form and the other by
Newton's method, and the Distort direction uses one way, Undistort the other. Its version 5 also takes the footprint
from the model, by differences over one pixel. IDistort and STMap read the U and V channels of the UV input at the
pixel and at its four neighbours, so that the derivatives of the map give the footprint; version 3 uses central
differences, one-sided where a neighbour has no UV (beyond the UV image, or transparent when the UV is
premultiplied). IDistort adds its UV, in pixels, to the pixel position; STMap maps its UV, from 0 to 1, to the source
format, after wrapping it.

The second stage filters the source at that position. When the host has attached a transform to the source (the
plug-ins concatenate the transforms upstream), the position and the footprint go through its inverse first, so the
original source is sampled once. Where the footprint is at most a pixel wide (the map magnifies), the Filter
parameter interpolates as usual. Where it is wider (the map minifies), the filter's kernel is stretched to the
footprint along each axis and applied as a separable filter, so that the result stays smooth as the map shrinks the
image; Box takes the mean over the footprint instead, from a summed-area table. A Blur Channel lengthens the footprint
by its value, in the same way. The last stage masks and mixes the result with the source and copies the channels
that are not processed. LensDistortion can also output the map itself as an STMap.

The regions that the host asks for come from the same maps. The region of definition of LensDistortion is the
bounding box of the edges of the source mapped by the inverse of the render map, sampled along each edge, with
rays cast from the center where the model has no inverse; the regions of interest are the render window mapped the
other way. IDistort keeps the source's region, and STMap the UV input's.

## Introduction

This document follows the code of [`Distortion.cpp`](Distortion.cpp) and of the lens models in
[`DistortionModel.h`](DistortionModel.h) and [`DistortionModel.cpp`](DistortionModel.cpp). It begins with the render
setup, which gathers everything the processor needs, and then presents the lens models, since LensDistortion's
positions, footprints and regions all come from them. The next three sections follow the processor for one output pixel:
its source position (LensDistortion, then IDistort and STMap), the footprint and the filtering, and the output. The
regions of definition and of interest come next, because they reuse the models and the position rules, then the
analysis, which finds the coefficients of a model from lines. The last sections cover the edge cases, the cost, a port
to the GPU, and the known differences from the reference host, and the references close the document. The figures are
made by [`doc/figures.py`](doc/figures.py), a standard-library Python script that reimplements the formulas in one or
two dimensions. It writes each figure as an SVG, its source, and renders it with `rsvg-convert` to the PNG shown here.

```mermaid
flowchart LR
    params["Parameters and inputs"] --> setup["1. render setup"]
    setup --> model["2. lens model"]
    model --> lens["3. LensDistortion: position from the model"]
    uv["UV input"] --> uvpos["4. IDistort, STMap: position from the UV"]
    setup --> uvpos
    lens --> sample["5. footprint and filtering"]
    uvpos --> sample
    src["Source"] --> sample
    sample --> out["6. mask, mix, channels"]
    out --> dst["Output"]
    model -.-> rod["7. region of definition"]
    model -.-> roi["8. regions of interest"]
```

The solid arrows are the render: the setup gives the model (for LensDistortion) or the UV channels (for IDistort and
STMap), each output pixel gets a source position from one of the two branches, and the filtering reads the source
there. The dotted arrows are the regions, which the host asks for before the render and which use the same model.

Two tutorials show these plug-ins at work: [LensDistortion: a tutorial on a building in
Hamburg](LensDistortion-tutorial.md) finds the distortion of a photograph and puts it back on an added element, and
[GridWarp: a tutorial on Big Buck Bunny](GridWarp-tutorial.md) applies a warp through STMap.

## 1. The render setup

Before any pixel is processed, [`setupAndProcess`](Distortion.cpp#L4353-L4528) checks the choice parameters (a value
that is not an option fails the render rather than render another option), fetches the output, the source and the
mask, and prepares the inputs of the processor ([`DistortionProcessor`](Distortion.cpp#L1558-L1648)). For IDistort
and STMap, the U, V, Alpha and Blur channels come from the UV input: on a multi-plane host, from the plane and channel
that each parameter names ([`fetchUVPlanes`](Distortion.cpp#L4129-L4204)), otherwise from the channels of one float
UV image ([`fetchUVChannels`](Distortion.cpp#L4206-L4284)). A missing U, V or Alpha channel is 1 (opaque), a missing
Blur Channel is 0 (no blur).

The setup also turns the parameters into the units of the render. The blur and the IDistort displacement are in
full-scale source pixels, so they are multiplied by the render scale; in version 3 they are in square pixels, so the
x scale is divided by the source pixel aspect ratio $p$ as well. The size $n$ of the source region of definition, in
pixels, bounds the kernels and the blurs. [`getRenderFormat`](Distortion.cpp#L4319-L4351) gives the format that the maps
refer to, in pixels at the render scale: LensDistortion's ([`getLensDistortionFormat`](Distortion.cpp#L3970-L4084),
from its Output Format parameter, the source format by default), the source format for STMap, whose UV range
$[0, 1]$ maps to it. [`getBlackOutside`](Distortion.cpp#L4311-L4317) reads Black Outside, which a host that folds the
edge handling of upstream transforms may override, and
[`distortionSourceTransformInverse`](Distortion.cpp#L4286-L4309) inverts the transform that the host attached to
the source, if any. For LensDistortion, the last piece is the lens model.

## 2. The lens models and their inverses

LensDistortion's map is a lens model, built at the render's format by
[`getDistortionModel`](Distortion.cpp#L3891-L3922), one function per model: the default radial model with an
anamorphic squeeze, an asymmetric term and a twist ([its builder](Distortion.cpp#L3598-L3633)), PFBarrel
([`newModelPFBarrel`](Distortion.cpp#L3635-L3658)), the five 3DE models, which share their camera parameters
([`get3DEParams`](Distortion.cpp#L3579-L3596), [`newModel3DEClassic`](Distortion.cpp#L3660-L3690),
[`newModel3DEAnamorphic6`](Distortion.cpp#L3692-L3748), [`newModel3DEFishEye8`](Distortion.cpp#L3750-L3778),
[`newModel3DEStandard`](Distortion.cpp#L3780-L3816), [`newModel3DEAnamorphic4`](Distortion.cpp#L3818-L3864)), and
PanoTools ([`newModelPanoTools`](Distortion.cpp#L3866-L3889)).

Every model is a [`DistortionModel`](DistortionModel.h#L29-L73) with two maps between pixel positions: `distort`,
from an undistorted position to the distorted one, and `undistort`, its inverse. A model gives one of them in closed
form, and the other is solved by Newton's method from the first
([`DistortionModelUndistort`](DistortionModel.h#L76-L101), [`DistortionModelDistort`](DistortionModel.h#L104-L129)).
The default model, for instance, gives `undistort` in normalised coordinates, where half the largest dimension of the
format is 1. Write $(x, y)$ for a distorted position relative to the distortion center, $r^2 = x^2 + y^2$, $k_1$ and
$k_2$ for the radial coefficients, $\sigma$ for the squeeze and $(a_x, a_y)$ for the asymmetric terms; then
([the formula](DistortionModel.cpp#L370-L402))

```math
x_u = \frac{x}{1 + \left( (k_1 + k_2 r^2)\, r^2 + a_x y^2 \right) / \sigma}, \qquad
y_u = \frac{y}{1 + (k_1 + k_2 r^2)\, r^2 + a_y x^2},
```

and the twist and the anamorphic scale rotate and scale the result about the center
([its class](DistortionModel.h#L185-L218)). Without squeeze or asymmetry, this is the radial map
$r_u = r / (1 + k_1 r^2 + k_2 r^4)$, which the figure below plots for three sets of coefficients.

![The radial part of the default model](doc/radial.png)

A positive $k_1$ bends the curve below the identity: the undistorted image is smaller than the distorted one. With
$`k_2 \gt 0`$ as well, the curve reaches a maximum, a fold of the model: beyond it, two distorted radii have the same
undistorted radius, and the undistorted radii above the maximum have no distorted one. `distort`, solved by Newton,
then does not converge there. The models report this through `distortConverged` and `undistortConverged`, which also
try a more robust solver before giving up, and which the region of definition and version 5 use.

## 3. LensDistortion: the source position of a pixel

With the model built, the processor finds the source position of each output pixel. The output is the source seen
through the model, so the position is the image of the pixel center $(x + \tfrac12, y + \tfrac12)$ by the map from
output to source ([`lensSourcePosition`](Distortion.cpp#L2457-L2502)): `undistort` for the Distort direction, since
the output is distorted and the source is not, and `distort` for Undistort. One of the two is solved: `distort` for
most models, `undistort` for PanoTools. When the output-to-source map is the solved one, version 5 is transparent
black where its solver does not converge, since no source position maps to the pixel, and where it converges to a
root that is not on the branch of the model that the image continues. At such a root, an eigenvalue of the Jacobian
of the closed-form map has a real part that is not positive: the determinant is not positive on a mirrored branch,
beyond a fold or a pole, and the trace is negative on a branch rotated by 180 degrees, where both the radial and the
tangential scale are negative (PanoTools with a negative $a$, far from the centre). The region of definition of
the other direction, which solves the same map, rejects those roots with the same test. Earlier versions take the
last estimate of the solver. When the output-to-source map is in closed form, every pixel has a source position.

The footprint is one source pixel in versions 2 to 4. Version 5 computes it from the model
([`lensFootprint`](Distortion.cpp#L1720-L1775)): the Jacobian $J$ of the output-to-source map, by differences over
one pixel. On the closed-form side, these are the differences of the map itself at the next pixels; on the solved
side, the inverse of the differences of the closed-form map over one source pixel, so that no other inverse is
solved per pixel. Where that matrix is singular, or a solve fails, the footprint is one pixel.

## 4. IDistort and STMap: the source position from the UV

IDistort and STMap get the same two things from their UV input instead
([`uvSourcePosition`](Distortion.cpp#L2395-L2455)). [`readUVPixels`](Distortion.cpp#L2280-L2324) reads U, V and the
UV alpha $a$ at the pixel and at its four neighbours ([`DistortionUVPixels`](Distortion.cpp#L2259-L2267)). With
Premultiplied, U, V and the blur are divided by $a$ (where $a \neq 0$). The derivatives of the UV over the output
position come from the neighbours ([`uvDerivatives`](Distortion.cpp#L2326-L2393)). Version 2 takes central
differences, with a missing neighbour replaced by the pixel itself. Version 3 takes central differences where both
neighbours have a UV, one-sided differences where only one has, and 0 where neither has; a neighbour has no UV beyond
the UV image, or, with Premultiplied, where its alpha is 0.

This matters at the edge of an object rendered over a transparent background, where the UV of the background is 0.
The figure below shows the width of the footprint along a row of an STMap whose U goes from 0 to 0.6 over an object
that ends at $x = 20$, with a source format 32 pixels wide.

![The footprint width of an STMap row at the edge of an object](doc/uv-footprint.png)

Inside the object, the footprint is one pixel in both versions. On the last pixel of the object, the central
difference of version 2 reads the background's U of 0 and gives a footprint of 9 pixels, a smear of the source along
the edge; version 3 ignores the transparent neighbour and keeps one pixel.

The UV then gets its offset and scale (UV Offset and UV Scale), and the two plug-ins turn it into a source position.
For IDistort, with $(u, v)$ the displacement in pixels and $p$ the pixel aspect ratio of version 3 (1 in version 2),
the position and its derivatives are

```math
s = \left(x + \tfrac12 + \frac{u}{p},\; y + \tfrac12 + v\right), \qquad
S = \begin{pmatrix} 1 + u_x & u_y \\ v_x & 1 + v_y \end{pmatrix},
```

where $u_x$, $u_y$, $v_x$ and $v_y$ are the derivatives of the UV along the output $x$ and $y$ (the $u$ ones divided
by $p$ too). For STMap, with $[X_1, X_2) \times [Y_1, Y_2)$ the source format in pixels
([`formatPixels`](Distortion.cpp#L2269-L2278)), $u$ and $v$ are first wrapped (Clamp, Repeat or Mirror), and

```math
s = \left(X_1 + u\,(X_2 - X_1),\; Y_1 + v\,(Y_2 - Y_1)\right), \qquad
S = \begin{pmatrix} u_x\,(X_2 - X_1) & u_y\,(X_2 - X_1) \\ v_x\,(Y_2 - Y_1) & v_y\,(Y_2 - Y_1) \end{pmatrix}.
```

The derivatives are taken before the wrap, so a Repeat does not make a footprint as wide as the image at each seam.
The Blur Channel's value, if any, comes along with the position
([`DistortionSourcePosition`](Distortion.cpp#L2246-L2257)).

## 5. The footprint and the filtering

The source position and its footprint are now known for every plug-in, and
[`sampleSource`](Distortion.cpp#L2544-L2660) turns them into a filtered value. It first applies the blur: with
$b_x$ and $b_y$ the blur along $x$ and $y$ in pixels at the render scale (the Blur Channel times Blur Scale where that
product is positive, else 0, at most $2n$), version 2 adds them to the lengths of the sides of the footprint
([`addBlurToFootprint`](Distortion.cpp#L1777-L1815)), and version 3 adds them to the widths of the separable kernel
below. The position and the footprints then go through the inverse $H$ of the upstream transform, if the host
attached one ([`toOriginalSource`](Distortion.cpp#L2504-L2542)): the position becomes $H(s)$ in homogeneous
coordinates, and each footprint is multiplied by the Jacobian of $H$ there, so that a transform upstream that shrinks
the image also stretches the filter. A position that $H$ sends to infinity is transparent black.

The next step decides how to filter. With $F$ the footprint (the model's in LensDistortion 5, otherwise the UV
footprint $S$, after the upstream transform), the width of the separable kernel along each axis is the length of the
corresponding row of $F$, between 1 and the widest kernel ([`separableKernelWidth`](Distortion.cpp#L1881-L1891)):

```math
w_x = \min\!\left(\max\!\left(1, \sqrt{F_{xx}^2 + F_{xy}^2}\right), w_{\max}\right), \qquad
w_y = \min\!\left(\max\!\left(1, \sqrt{F_{yy}^2 + F_{yx}^2}\right), w_{\max}\right),
```

with $`w_{\max} = 2\,n + 1`$ for the source size $n$, so that one pixel plus the largest blur, $2n$
([`separableMaxBlur`](Distortion.cpp#L1850-L1857)), is that cap too ([`separableMaxWidth`](Distortion.cpp#L1840-L1848)).
With a blur, [`separableBlurWidths`](Distortion.cpp#L1900-L1919) lengthens the rows of the footprint by the blur
first. Where both widths are one pixel, up to a tolerance of $1/127$ that absorbs the float rounding of an identity
map ([`separableWidthIsOnePixel`](Distortion.cpp#L1893-L1898)), the map magnifies, and the filter interpolates the
source at the position as a transform would. Where a width is larger, the map minifies, and the filter's continuous
kernel (SupportExt's [`ofxsFilterKernel`](../SupportExt/ofxsFilter.h#L1403-L1431)) is stretched to the width along that axis
([`separableWeights`](Distortion.cpp#L1921-L1959)): the weight of the pixel center $i + \tfrac12$ along $x$ is
$k\big((i + \tfrac12 - s_x)/w_x\big)$, normalised. The figure below shows the Keys kernel, the cubic convolution of
Keys (1981) [[1]](#ref-1), at the same position with a width of 1 and stretched to 3 pixels.

![The Keys kernel at a width of 1 and stretched to 3 pixels](doc/kernel-stretch.png)

At a width of 1, the kernel interpolates between the four nearest pixels; stretched to 3, it averages about twelve
pixels with the same shape, so the output is the source low-passed to the size of the footprint and the map does
not alias. The kernel is continuous in the width, so the output does not jump where the map goes from magnifying to
minifying.

[`separableBlurSample`](Distortion.cpp#L2079-L2215) applies the separable kernel. A kernel wider than 64 taps reads
cells instead of pixels: each tap is the mean of a cell of a stride of pixels, centred on the tap, from a summed-area
table of the source, as Crow (1984) [[2]](#ref-2) introduced it ([`SummedAreaTable`](Distortion.cpp#L1184-L1502),
built the first time a pixel needs it, [`LazySummedAreaTable`](Distortion.cpp#L1504-L1529)), so that a wide blur costs
at most 64 by 64 cells. The cells along an axis are contiguous, so the table is read once at each corner of the grid
of cells, about 65 by 65 reads, and each cell's sum is the difference of its four corners in that grid
([`separableAxisEdges`](Distortion.cpp#L2035-L2056)). [`separableAxisCells`](Distortion.cpp#L1996-L2033) merges the cells beyond the image, which
all read black or the edge, and [`SeparableRange`](Distortion.cpp#L2058-L2077) keeps the range of the values read for
the filters that clamp. Box is a mean over the footprint rather than a kernel:
[`boxBlurSample`](Distortion.cpp#L2217-L2244) averages the source over the bounding box of the footprint, from the
summed-area table, in constant time for any size.

The cases end up as follows. Impulse takes the pixel that contains the position; in IDistort and STMap 3, plus a
tie-break of $10^{-4}$ pixel (or the position times the float epsilon), so that a float UV map aimed at the pixel
edges takes the pixel after the edge ([`nearestPixelTieBreak`](Distortion.cpp#L1167-L1172)). In IDistort and STMap 3
and in LensDistortion 5, the other filters interpolate where the map magnifies and use the stretched kernel where it
minifies or with a blur. Box takes the footprint mean in both cases (by supersampling where the footprint is at most
a pixel, from the summed-area table beyond), and the per-pixel interpolation where the position or the footprint is
not finite. The earlier versions filter by supersampling over the footprint, the blurred one in version 2: the
filter interpolates at several points spread over the footprint and averages them, which is a plain interpolation
for a footprint of one pixel. A premultiplied UV with an alpha of 0 gives transparent black, and version 2
multiplies the output by the UV alpha.

## 6. The output

The value is finished by [`writePixel`](Distortion.cpp#L2662-L2701), which masks and mixes it with the source and
copies the channels that are not processed. [`multiThreadProcessImages`](Distortion.cpp#L2784-L2841) runs the three
stages for every pixel of the render window. With the STMap Output Mode, LensDistortion writes the map instead of the
image: the red and green channels are the source position normalised to the format,
$`\big((s_x - X_1)/(X_2 - X_1),\; (s_y - Y_1)/(Y_2 - Y_1)\big)`$, and blue and alpha are 1, which STMap can apply later
to any image of that format.

## 7. The region of definition

The host asks for the region of definition before the render, and each plug-in answers from its map
([`getRegionOfDefinition`](Distortion.cpp#L5489-L5526)). STMap's is the UV input's, since the output has the
geometry of the map, and IDistort's is the source's. LensDistortion's is the region where the distorted source lands
([`getLensDistortionRoD`](Distortion.cpp#L5390-L5473)): write $G$ for the render map, from output to source
positions, and $F$ for its inverse, so that the output is non-zero at $F$ of the source.
[`lensDistortionRoDEdges`](Distortion.cpp#L5244-L5309) maps points along the edges of the source region by $F$, about
one every 32 pixels (from 10 to 60 intervals per edge), and takes their bounding box. The figure below shows it for a
16:9 source and $k_1 = -0.2$, in normalised coordinates.

![The region of definition: the edges of the source through distort](doc/rod-edges.png)

The curved image of the edges lies inside the source region, and the bounding box of the samples follows it; between
the samples, the box misses the curve by the square of the interval, a fraction of a pixel.

Where $F$ is solved and does not converge for some samples (beyond a fold, or from a starting point beyond a pole of
$G$), their results may be arbitrarily far away and are not used.
[`lensDistortionRoDFallback`](Distortion.cpp#L5311-L5343) then makes the region contain the format and the source
region, since the render, which maps the output by $G$ in closed form there, shows a mirrored copy of the source
beyond a fold (only a solved output-to-source map is checked for mirrored or rotated roots), and casts rays from
the image of the source center, using $G$ only, to find where the image ends along each direction
([`lensDistortionRoDRays`](Distortion.cpp#L5170-L5241)): it ends where $G$ leaves the source region or leaves the
image's branch (a non-positive determinant or trace of its Jacobian). A margin of 2 pixels is added, 3 with Black
Outside (or on a host that may replace it), and with Crop To Format,
[`cropLensDistortionRoD`](Distortion.cpp#L5345-L5388) clamps each side of the region to the format where the source
was inside it, so that a distortion does not grow the format.

## 8. The regions of interest

The regions of interest are the other half of the same reasoning
([`getRegionsOfInterest`](Distortion.cpp#L5012-L5048)).
IDistort and STMap may read anywhere in the source, so they ask for its whole region, and for the render window of
the UV input, one pixel larger for the derivatives. LensDistortion maps the edges of the render window by $G$, ten
intervals per edge, and takes their bounding box with a margin ([`getLensDistortionRoI`](Distortion.cpp#L4892-L5010)).
In version 5 with the Image output, the margin also holds the radius of the kernel stretched over the widest
footprint at those points.

## Analysis

The models above need coefficients. The analysis finds them, for the chosen Model, from lines: polylines over things that
are straight in the scene, in the original image. [LensDistortion's lens analysis: specification](LensAnalysis.md)
describes its parameters, its viewer tools, and how it finds lines and edges in the image.

In the viewer, the user picks the Add Line tool of the Analysis page, clicks three points or more along each straight
thing (the edge of a wall, a row of windows, a kerb), and ends each line with Enter. Snap to Edge can then move the
points of the lines that follow an edge onto it. Lines near the edges of the image, in several directions, say the most,
because the distortion is largest there and because a line through the center of the distortion stays straight whatever
the lens. When the lens and its focus don't change during the shot, lines may be drawn on several frames, which all
count. Solve then sets the coefficients of the model, and its center unless Solve Center is off, and removes their
animation. For the default model, these are K1, K2, Center and, with an anamorphic lens, Asymmetric.

Once solved, each line is green if its error is within Threshold, and red above it. The error is the root mean square
distance of the points to a straight line, in pixels of the source, and it is shown next to the pen over a line. A red
line usually follows something that isn't straight: Reject deletes all of these, and Solve then searches again, from
these coefficients and from the defaults. The errors are always those of the current coefficients, so a line that is
moved, or added, takes its colour at once. Result names the line with the largest error, by its frame and its ends in
pixels. Look at it even when it is green: one point clicked 10 pixels off leaves an error of about 3 pixels on its line,
and spoils the correction by more than that elsewhere. When no valid correction is found, the coefficients stay, and the
lines, Result and Solve Error show the errors with these. Result and Solve Error are those of the last Solve: after a
change of Model or Lens, only the colours follow the new one, until Solve is pressed again.

The coefficients are relative to the size and to the center of Format. With Default, that is the format of the Source
image, so they give another distortion on a render that has overscan in a larger format. For such a render, set Format to
Size, and Bottom Left and Size to the area of the original image in it, wherever that area is. Overscan outside an
unchanged format needs nothing.

With an anamorphic lens, 3DE Classic and the 3DE4 anamorphic models, at least two of the lines must be oblique, because
horizontal and vertical lines alone hardly tell the terms that differ between $x$ and $y$, such as Asymmetric, from the
others. Result names the coefficients whose values are uncertain. Squeeze, Twist, Lens Rotation, and the field of
view, focal length, filmback and pixel aspect of the 3DE models must be right before Solve: they change how lines bend,
but they are known from the lens and the camera, and a few lines would mix them up with the coefficients.

The lines belong to the original image. When Direction is Undistort, the viewer shows the corrected image, so the
overlay draws each point where the correction puts it, and takes a click back through the inverse of the model: the
lines stay on the things that they follow, and look straighter as the coefficients get better. When Direction is
Distort, the viewer is taken to show the original image, and the points are drawn where they are stored. The points are
kept in canonical coordinates, at full resolution, so a proxy render doesn't change them, and the solver gets them in
pixels of the source, with $x$ divided by the pixel aspect ratio ([`toPixels`](LensAnalysis.cpp#L338-L353)). The lines
are in a hidden text parameter of the node ([`LensLines.h`](LensLines.h)), which is saved with the project. Each action
in the viewer sets it once, so it is one undo step, and none of them makes the host render again.

Two buttons make the lines from the Source instead. Detect is for a filmed chart: a checkerboard, a grid of dots or a
grid of lines, which should fill the image up to its edges, where the distortion is the largest. It makes lines of the
rows, the columns and the diagonals of the chart ([`LensChart::detect`](LensChart.cpp#L1306-L1365)), and Solve is
pressed after it. Find Lines is for an ordinary shot with long straight edges, such as buildings or a room. It detects
the edges ([`EdgeDetector::detect`](EdgeDetector.cpp#L452-L470)), but for those of black bars, cuts them into straight
segments, solves, and starts again with the coefficients found, since a segment is easier to recognise on a corrected
image ([`LensFindLines::find`](LensFindLines.cpp#L673-L679)). Both read the current frame, or every N frames from it.
The lines that they make replace those that they made before on these frames, and the lines drawn by hand stay and count
in Solve too. Both read the values of a byte image as they are, and the square root of those of a float image, which is
usually linear, so that the bright parts don't hide the others.

### How the solver works

A lens without distortion shows straight things straight. The solver ([`solve`](LensSolve.cpp#L622-L807)) looks for the
coefficients that make all the lines straight at once, which is the plumb-line method of Brown (1971) [[3]](#ref-3),
also used by Devernay and Faugeras (2001) [[4]](#ref-4). It only sees whether lines are straight, so it can't find what
keeps them straight: a shift, a rotation, a scale or a squeeze of the corrected image, or a change of perspective. The
parameters that do only that, such as Scale, keep the user's values. So do those that describe the lens or the camera,
such as Squeeze and the focal length: they change the distortion too, and must be right before the lines are solved.
[Section 5 of LensAnalysis.md](LensAnalysis.md#5-what-is-solved-for-each-model) lists the coefficients that are solved
for each model, with their defaults, scales and stages, which [`LensModels.cpp`](LensModels.cpp) holds. The
[`Problem`](LensSolve.h#L50-L56) that the solver gets has the other coefficients and a function that builds the model
from their values. The solver knows nothing else of the model, and calls only its `undistortConverged`.

**The distance.** Let $d_i$ be the points of a line in the original image, $u(d)$ their undistorted positions with the
coefficients $k$, and $n \cdot u = \rho$ a straight line, with $n$ of length 1. The distance of $u(d_i)$ to that line
would be a poor measure, since a correction that shrinks the image makes it smaller. The solver takes the distance by
which the point has to move in the original image to fall on the line. To the first order, moving $d$ by $\delta$ moves
$u$ by $J \delta$, where $J$ is the derivative of $u$ at $d$, so that distance is

```math
r_i = \frac{n \cdot u(d_i) - \rho}{\lVert J_i^{\mathsf T} n \rVert},
```

known as the Sampson distance, in pixels. $J$ comes from central differences over 0.01 pixel on each side
([`undistortPoint`](LensSolve.cpp#L51-L78)), so that it works for all the models.

**The straight line** of each polyline is not an unknown: it is fitted again for each set of coefficients
([`fitLine`](LensSolve.cpp#L158-L212)). With the weights $w_i = 1 / \lVert J_i^{\mathsf T} n \rVert^2$, the line that
minimises $\sum_i r_i^2$ goes through the weighted mean of the $u(d_i)$, and its direction is the main axis of their
weighted second moments. The weights depend on $n$, so the fit starts with $w_i = 1$ and is repeated three times. A
normal and its opposite give the same line and opposite residuals $r_i$. When the residuals are differentiated, the
normals therefore take the signs of those at the current coefficients.

**The cost** adds a weak pull to the defaults:

```math
E(k) = \sum_{\text{lines}} \sum_i r_i^2 \;+\; \sigma^2 \sum_p \left( \frac{k_p - k_p^0}{s_p} \right)^2,
```

where $k_p^0$ is the default of coefficient $p$ (no distortion, or a centered lens), $s_p$ is the range of its values on
real lenses ([`Coefficient`](LensSolve.h#L42-L48)), and $\sigma$ is the noise of the points in pixels. The pull is
negligible for a coefficient that the lines determine. Without it, one that they don't determine could take any value,
such as a center far outside the image.

**The minimum** is found by the Levenberg-Marquardt method ([`minimize`](LensSolve.cpp#L431-L499)), with derivatives by
central differences over $10^{-5} s_p$ on each side ([`derivatives`](LensSolve.cpp#L378-L408)). A step that doesn't
decrease the cost is tried again with more damping. The search ends when a step decreases the cost by less than
$10^{-10}$ of its value, or when 15 tries fail. A step is also refused if the model folds the image: at each point of
the lines, and on a grid of 17 by 11 positions over the format plus 5 % on each side
([`isUnfolded`](LensSolve.cpp#L104-L146)), the model must converge, and the determinant and the trace of $J$ must be
positive, as in the render ([section 3](#3-lensdistortion-the-source-position-of-a-pixel)). Beyond a pole of the
spherical model, where its denominator is negative, one of the two is negative. An anamorphic model has a denominator
for each coordinate, and both can be positive where only one denominator is negative. But $u$ jumps to the opposite side
at a pole, so the solver also checks that from each position of the grid to the next, $u$ moves in the direction that
$J$ gives. This check is not exact. A pole that only crosses a corner of the 5 % around the format can pass between the
positions of the grid; it is then outside the image, and the points of the lines are always checked one by one. The
other way round, a model without a pole is refused if it stretches the image so much, near a pole that lies just
outside, that $J$ at one position says nothing of the next one.

A fisheye projection stops at 90 degrees from its axis, and its model limits the radius of the plain image there.
Beyond, $u$ is constant along the radius and the determinant of $J$ is 0, up to rounding. This is not a fold: the grid
leaves out the positions where the determinant is less than $10^{-6}$ in absolute value. A line with a point there still
gives no solution.

```mermaid
flowchart TD
    start{"current values = defaults?"} -- no --> current["from the current values, all the coefficients at once"]
    start --> stages["from the defaults, in stages"]
    start --> once["from the defaults, all the coefficients at once"]
    current --> last["for each search: the last pass, with the noise from its residuals"]
    stages --> last
    once --> last
    last --> fold{"does one end without a fold in the image, with at most noise to gain beyond one?"}
    fold -- no --> none["no solution"]
    fold -- yes --> best["the one with the smallest cost"]
    best --> visible{"visible distortion?"}
    visible -- no --> defaults["the defaults"]
    visible -- yes --> result["the solution"]
```

**The searches.** The cost may have several minima, above all with the 20 coefficients of the largest model, so several
searches run and the solution with the smallest cost is kept. One starts from the current values, if they are not
the defaults, with all the coefficients at once. One starts from the defaults and adds the coefficients in stages: for
the default model, $k_1$ alone, then all but the center, then all. If a stage before the last ends against a fold, its
coefficients were making up for those still missing, so it is undone before the next one. The last one starts from the
defaults with all the coefficients at once. These searches take $\sigma = 1$.

The searches with all the coefficients at once look for folds at the points of the lines only, not on the grid. Before
its coefficients balance each other, a model may fold a corner that no line reaches, and a search that can't cross this
fold would stop there. Such a search may also end at a model that folds a corner, since noise moves the minimum. Then
the solver looks for a model without a fold that fits the lines as well up to their noise
([`unfold`](LensSolve.cpp#L513-L553)). For each coefficient $p$, it moves along column $p$ of the matrix $C$ below,
which is the way that the other coefficients follow when that one changes, both ways, until the cost has grown by about
$(3 P + 4)\,\hat\sigma^2$.

Each search ends with a pass that refuses every fold. The noise is estimated from the residuals of the search,

```math
\hat\sigma = \sqrt{ \frac{\sum r^2}{\sum_{\text{lines}} (m - 2) - P} },
```

for lines of $m$ points and $P$ coefficients, since two points of each line only place it, and this pass takes
$\sigma = \hat\sigma$, kept between 0.05 and 1. It may end against a fold, where a refused step would decrease the cost.
If that step would gain no more than noise does, as in the next paragraph but with $\hat\sigma$ at most 1, the lines
hardly tell what is beyond, and the search has found a solution.

A narrow fold can pass between the positions of the grid, above all with PanoTools and with the 20 coefficients of the
largest model. So each solution is checked again on a grid of 65 by 41 positions over the format alone, and left out if
it folds there. This grid has no margin, because a good solution may have such a fold just outside the image. A fold
narrower than the distance between these positions, 30 pixels in HD, can still pass.

Of the solutions left, the solver keeps the one with the smallest cost $E$, with $\sigma$ the smallest $\hat\sigma$ of
them, between 0.05 and 1. The pull counts here: with few lines, several solutions may fit equally well, and the one
closest to the defaults is the most likely. If no search finds a solution, there is none: the lines probably don't
follow straight things, or the model doesn't fit the lens.

**No visible distortion.** The solution always fits the lines a little better than the defaults, if only by following
their noise. When it decreases $\sum r^2$ by at most $(3 P + 4)\,\hat\sigma^2$ (with $\hat\sigma$ at least 0.05), which
noise alone does in about 99 % of the cases or more, and $\hat\sigma$ is at most 1, the solver returns the defaults and
says why ([`Solution`](LensSolve.h#L66-L78)): either all the lines pass within 1 % of the format's larger side from its
center, and such lines stay straight whatever the radial distortion, or the lines are elsewhere and straight, so there
is nothing to correct. A larger $\hat\sigma$ comes from a line that doesn't follow something straight. It says nothing
of the other lines, so the solution is kept, and the error of each line shows which one is wrong.

**The uncertainty.** The error of the solution, $\sqrt{\mathrm{mean}(r^2)}$, says whether the lines are straight, not
whether the coefficients are right. With $J_k$ the derivatives of the residuals with respect to the coefficients, their
covariance is

```math
C = \left( \frac{J_k^{\mathsf T} J_k}{\sigma^2} + \mathrm{diag}\!\left(\frac{1}{s_p^2}\right) \right)^{-1},
\qquad \sigma = \max(\hat\sigma, 1),
```

and a coefficient is not determined by the lines when $\sqrt{C_{pp}} \gt s_p / 2$. This happens to the center when there
is no distortion, and to the asymmetric terms of an anamorphic lens when all the lines are horizontal or vertical. To
the first order, a horizontal line at $y$ bends by $y\,(k_1 + a_y)\,x^2$ and a vertical one at $x$ by
$x\,(k_1 + a_x)\,y^2$, so that $k_1$ and the asymmetric terms compensate each other. Two oblique lines tell them apart.

**The lines.** A line of $m$ points brings $m - 2$ measurements. The solver needs two lines of three points or more and
as many measurements as coefficients ([`missingPoints`](LensSolve.cpp#L557-L585) gives the number of points to add), and
ignores the lines of two points. [`lineErrors`](LensSolve.cpp#L601-L620) gives the error of each line, the root mean
square of its $r_i$. A line that doesn't follow something straight bends the solution, so the lines near it get a larger
error too. When there is no solution, the errors are those with the current values. The lines are saved as text
([`format`](LensLines.cpp#L137-L167), [`parse`](LensLines.cpp#L110-L135)), with the frame of each line and at most three
decimals, whatever the locale.

## Edge cases

The general rules above leave a few situations that need a decision, and each is listed here with what the plug-ins
do.

- **No inverse** (LensDistortion, beyond a fold of the model): where the output-to-source map is solved, version 5
  gives transparent black where its solver does not converge, or converges to a root on a mirrored or rotated
  branch of the model; versions 2 to 4 take the last estimate of the solver.
- **A degenerate model** (a Squeeze or an anamorphic Scale below 0.001, which the model's preconditions exclude):
  it is taken as 0.001, and the margins of the regions keep a region that the model maps to a line non-empty.
- **A NaN or infinite UV, blur or footprint**: the per-pixel interpolation of the filter, which gives black (or the
  edge pixel without Black Outside), also for Box, which would otherwise integrate an infinite area.
- **Premultiplied with an alpha of 0** (IDistort, STMap 3): transparent black, and that pixel is no neighbour for the
  derivatives.
- **A huge blur or footprint**: the kernels are at most $`2\,b_{\max} + 1`$ pixels wide, $b_{\max}$ the size of the
  source, and positions beyond $10^9$ pixels are black, so a wild map costs a bounded time.
- **A format less than a pixel wide** (STMap output): its U (or V) is 0.
- **A transform attached upstream that is not invertible**: it is ignored, as if there were none.
- **Black Outside off**: the source's edge pixels repeat beyond it; on a host that folds the edge handling of
  upstream transforms, the folded setting replaces this one.
- **A choice value that is not an option** (a corrupt project): the render fails with an error, and the regions use
  one of the options.

## Cost

Each output pixel costs one evaluation of the map and of its footprint, and one filtered read. For LensDistortion,
the map is a closed-form model or a Newton solve of a few iterations, and version 5 adds two more evaluations for the
footprint; the STMap Output Mode followed by STMap avoids recomputing a static model on every frame. For IDistort
and STMap, the map is five reads of the UV. The filtered read is the filter's ordinary interpolation where the map
magnifies, and a separable kernel of $w_x$ by $w_y$ taps where it minifies or blurs, at most 64 by 64 cells (and
about 65 by 65 reads of the summed-area table): that cost grows with the blur up to a kernel of 64 pixels (a blur
of about 15 pixels with Cubic), then stays bounded, but does not drop to a constant; Box is
four reads of the summed-area table, which is built once per render, in one pass over the source, the first time it
is needed. The region of definition costs up to 240 evaluations of $F$, plus a few hundred rays when some do not
converge.

## Porting to the GPU

The [cost](#cost) is one map evaluation and one filtered read per output pixel, with no dependency between pixels, and
the only image-wide work is the summed-area table. That makes a GPU port possible for all three plug-ins, and worth it
where the filtered read is wide (minifying maps and Blur Channels), since that read is where the time goes. The stages
do not fit equally well, though: the sampler and the UV positions are plain gathers, the lens models are a lot of
double-precision code, and the summed-area table is a prefix sum whose precision depends on the API.

```mermaid
flowchart LR
    cpu["CPU: setup, regions, model"] --> map["map: position and footprint"]
    uv["UV input"] --> map
    src["Source"] --> sat["summed-area table: rows, then columns"]
    map --> sample["filtered read"]
    sat -.-> sample
    src --> sample
    sample --> out["mask, mix, channels"]
```

The setup ([`setupAndProcess`](Distortion.cpp#L4353-L4528)) and the regions
([`getRegionOfDefinition`](Distortion.cpp#L5489-L5526), [`getRegionsOfInterest`](Distortion.cpp#L5012-L5048)) stay on
the CPU: the host asks for the regions before the render, and the setup only produces constants for the kernels. The
UV positions of IDistort and STMap ([`uvSourcePosition`](Distortion.cpp#L2395-L2455)) are one thread per output pixel
that reads the UV at the pixel and at its four neighbours, a five-point stencil that neighbouring threads share, so a
tile in shared or threadgroup memory saves reads but is not needed. LensDistortion's positions
([`lensSourcePosition`](Distortion.cpp#L2457-L2502), [`lensFootprint`](Distortion.cpp#L1720-L1775)) are per pixel too,
but they run the lens models, eight classes of closed forms and Newton solves written in double
([`DistortionModel`](DistortionModel.h#L29-L73)). Rewriting them as kernels means porting every model and checking its
convergence in float. The other way is to compute LensDistortion's map on the CPU, in double, as the STMap Output Mode
already does for the position, together with its footprint, and to upload it as an image of six floats per pixel:
LensDistortion then shares the GPU path of STMap, and a static model can keep its map from frame to frame.

The filtered read ([`sampleSource`](Distortion.cpp#L2544-L2660)) is one thread per output pixel. Where the map
magnifies, it is the filter's ordinary interpolation; where it minifies or blurs, it is the separable kernel of
[`separableBlurSample`](Distortion.cpp#L2079-L2215), up to 64 by 64 taps or cells whose weights depend on the
footprint of that pixel. Since every pixel has its own kernel, the image cannot be filtered in two separable passes,
as a fixed blur would be, and the read stays a gather over a window that grows with the footprint. Neighbouring pixels
read overlapping windows, so caches do most of the work, and a pixel that interpolates next to one that reads 4096
cells makes its threads diverge, which costs time but not correctness. The summed-area table
([`SummedAreaTable`](Distortion.cpp#L1184-L1502)) is the image-wide part: a prefix sum along the rows, then along the
columns, which a GPU does as a parallel scan, one pass per axis. The CPU builds it only the first time a pixel needs
it ([`LazySummedAreaTable`](Distortion.cpp#L1504-L1529)); a GPU has to decide before the read, from the Box filter, a
Blur Channel, or a first pass over the footprints that finds the widest one with an atomic maximum, which gives the
same result in any order. The memory traffic is then one pass for the map (or its upload), two for the table when it
is needed, one for the read, and the output, with the map and the table as the only intermediate buffers.

Precision is what decides the table. The CPU sums in double, four values per pixel, so a mean over a small box taken
as the difference of two large sums keeps its digits. In float, the sums of a 4K image of values near 1 reach
millions, where a float has a step of about a half, so a small box loses its mean entirely. CUDA and OpenCL with
`cl_khr_fp64` can keep the table in double: consumer GPUs run double much slower than float, but a scan is limited by
memory, not arithmetic. Metal has no double, and neither does the OpenGL of macOS, which runs on Metal, so there the
table needs another scheme, such as per-tile tables relative to the tile with a coarse table of the tile sums, which
keeps the sums small. The rest of the read is fine in float: positions of a few thousand pixels keep better than
$10^{-3}$ pixel, and the tie-break of Impulse already scales with the float epsilon of the position. No stage needs
atomics beyond the order-independent maximum, so the result is deterministic on one device and differs from the CPU by
the rounding of float operations. The NaN and infinity rules (a non-finite UV, blur or footprint falls back to the
per-pixel interpolation, a position beyond $10^9$ pixels is black) rely on tests that fast-math compilers remove: the
kernels must be built without CUDA's `--use_fast_math`, with Metal's fast math turned off (it is on by default in the
Metal compiler), and without OpenCL's `-cl-fast-relaxed-math` or `-cl-finite-math-only`.

Of the four APIs, OpenGL covers the map, the UV positions and the read as fragment shaders that read their inputs with
`texelFetch` (OpenGL 3.0), but its scans need fragment passes that double their stride, a logarithmic number of passes
per axis, since compute shaders arrive only in OpenGL 4.3, beyond the 4.1 of macOS. CUDA, Metal and OpenCL run the
same kernels as compute dispatches, and their scans are ordinary. In every API, the plug-ins' filters stay their own:
the hardware bilinear filter of a texture sampler computes its weights in fixed point, with as few as 8 bits of
fraction, and knows none of the stretched kernels, so the kernels read exact pixels, weight them themselves, and test
Black Outside and the repeated edges against the source box rather than through sampler address modes. The kernels are
arithmetic on floats, so one source in a C subset, with macros for the address spaces and the thread index, can serve
CUDA, OpenCL C and the Metal Shading Language, and GLSL needs a wrapper of its own. OpenGL is the API to target first,
for IDistort and STMap without the table, since this repository already builds OpenGL renders (Shadertoy) and it needs
no new build dependency; then Metal, with the tiled table, which also gives the scheme for OpenGL's table; then CUDA
and OpenCL, which can keep the table in double.

On the OFX side, each plug-in declares the APIs it was built with on its descriptor:
`kOfxImageEffectPropOpenGLRenderSupported` ("true", never "needed"), `kOfxImageEffectPropCudaRenderSupported` with
`kOfxImageEffectPropCudaStreamSupported`, `kOfxImageEffectPropMetalRenderSupported` and
`kOfxImageEffectPropOpenCLRenderSupported`, all from OFX 1.5. In a render action, the host says which one it chose
with `kOfxImageEffectPropOpenGLEnabled`, `kOfxImageEffectPropCudaEnabled`, `kOfxImageEffectPropMetalEnabled` or
`kOfxImageEffectPropOpenCLEnabled`, and passes the queue to use in `kOfxImageEffectPropCudaStream`,
`kOfxImageEffectPropMetalCommandQueue` or `kOfxImageEffectPropOpenCLCommandQueue`; the plug-in enqueues its passes
there and does not wait for them. With OpenGL, the images are textures (`kOfxImageEffectPropOpenGLTextureIndex` and
`kOfxImageEffectPropOpenGLTextureTarget`), and the shader programs are built in `kOfxActionOpenGLContextAttached` and
freed in `kOfxActionOpenGLContextDetached`. The UV input is one more clip, so it arrives on the GPU like the source;
on a multi-plane host, its planes come through the same clip. The CPU path stays, and
`kOfxImageEffectPropCPURenderSupported` (OFX 1.5.1) stays at its default, "true": it is the render on hosts without
these APIs, OFX 1.4 hosts among them, which never set the enabled properties. The older majors (IDistort and STMap 2,
LensDistortion 2 to 4) have descriptors of their own, which declare no GPU API and keep rendering on the CPU. Natron's
2.6 branch renders OFX plug-ins with Metal, CUDA, OpenCL and OpenGL, tried in that order when a plug-in supports
several, and on the CPU otherwise. The plug-ins have no OpenGL render today, so there is nothing to reuse but the
plumbing of the plug-ins that have one.

The port is large: the sampler with its six filters and the edge rules, the table in two precision schemes, the UV
positions, the map upload of LensDistortion, the OFX plumbing of each API, and tests against the CPU renders for each
plug-in. The order is the filtered read with the UV positions of STMap and IDistort 3 first, for the filters that need
no table, then the table (Box and the widest footprints), then LensDistortion 5 with its map computed on the CPU and
uploaded, and the lens models as kernels last, only if the upload turns out to cost more than the map.

## Known differences from the reference host

The plug-ins match the reference renders of ramps and checkers at the tolerances of the tests, except in the cases
below, where the difference is a choice.

- **Premultiplied** (IDistort, STMap): the reference documents its premultiplied option as describing a UV input
  premultiplied by its alpha, but its renders do not change with it. The plug-ins follow the description: they divide
  the UV and the blur by the UV alpha.
- **Box without a blur** (IDistort, STMap): the reference renders Box as Cubic when there is no Blur Channel, and as
  a mean over the footprint with one. The plug-ins always take the footprint mean, as Transform's Box does.
- **The UV derivatives** (IDistort, STMap): the reference takes forward differences on every pixel, so its footprint
  is half a pixel off, and it is one pixel on the last column and row even where the map minifies. The plug-ins take
  central differences, one-sided at the edges.
- **Impulse** (IDistort, STMap): the reference adds 0.01 pixel to the position before taking the pixel, which shifts
  the image near the pixel edges. The plug-ins take the pixel that contains the position, with a tie-break of
  $10^{-4}$ pixel for float maps.
- **Beyond a fold** (LensDistortion): where the model has no inverse, the plug-in is transparent black, and near the
  fold its inverse differs from the reference's estimate.
- **Very wide footprints** (IDistort with a UV Scale of $-1000$ or $1100$ on a 32-pixel image, a footprint of 62.5
  to 137.5 pixels): on the column and the row whose samples stay inside that image, the reference's renders match a
  kernel 64 pixels wide at both scales (the widest of the widths $64/m$ below), and each even row (column) repeats the
  one before it, as if the sample position stepped by two pixels, so a smooth ramp gets stairs. The plug-ins stretch
  the kernel over the footprint, up to twice the source's size plus one pixel (65 there, close to the reference's
  64), at the exact sample position, so the ramp stays smooth. A blur is at most twice the source's size, so the
  blurred kernel has the same cap.
- **Filter precision**: the reference rounds the scale of a stretched kernel to multiples of $1/64$ and its argument to
  steps of $1/64$, and it gives the longer row of the footprint its length and the other axis the area divided by it,
  so its widths swap where the two rows have the same length. Its renders match kernels $64/m$ pixels wide for a whole
  $m$, with no width between 32 and 64 pixels: on a 32-pixel image, a blur of 40 pixels renders 32 pixels wide. The
  plug-ins evaluate the kernel at the exact width and argument, with widths that are continuous in the footprint and
  the blur.

## References

- <a id="ref-1"></a>[1] R. G. Keys, "Cubic convolution interpolation for digital image processing", IEEE Transactions on Acoustics, Speech, and Signal Processing, 29(6):1153-1160, 1981. <https://doi.org/10.1109/TASSP.1981.1163711>
- <a id="ref-2"></a>[2] F. C. Crow, "Summed-area tables for texture mapping", Computer Graphics (Proceedings of SIGGRAPH 84), 18(3):207-212, 1984. <https://doi.org/10.1145/964965.808600>
- <a id="ref-3"></a>[3] D. C. Brown, "Close-range camera calibration", Photogrammetric Engineering, 37(8):855-866, 1971.
- <a id="ref-4"></a>[4] F. Devernay and O. Faugeras, "Straight lines have to be straight", Machine Vision and Applications, 13(1):14-24, 2001. <https://doi.org/10.1007/PL00013269>
