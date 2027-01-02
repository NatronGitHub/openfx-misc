# GodRays: rays from a light by averaging transformed copies

## TL;DR

GodRays averages an image over a range of transforms that go from no transform to a full one: scaled about a light
position, the copies streak away from it as crepuscular rays, and translated or rotated, they make a directional or a
spin blur. Each copy is darkened from From Color towards To Color as it gets further along the range. Version 2 builds
the $2^{\text{Steps}}$ copies in Steps passes, each averaging the previous image with a transformed copy of itself;
version 1, kept for old projects, samples the source through every transform at each output pixel. Version 2 also
renders on the GPU, with OpenCL, Metal and CUDA.

## Summary

The parameters describe one full transform $M$, made of a translation, a rotation, a scale and skews about a center,
as in the Transform plug-in. GodRays does not apply $M$ itself: it applies its fractional powers $M^a$ for the
amounts $a = k/N$, $k = 0, \dots, N-1$, with $N = 2^{\text{Steps}}$, and averages the $N$ results. The amount 0 is
the source, untouched, and the last copy is at $(N-1)/N$ of the way to $M$. A fractional power interpolates every
control in the way that composes: the rotation and the skews grow linearly with $a$, the scale geometrically
($s^a$), and the translation follows them, so that $M^a \circ M^b = M^{a+b}$ wherever the controls form a
one-parameter group. A light at the center with a Scale above 1 thus gives rays that start at the light and fade
outwards.

Each copy is multiplied by a color that goes geometrically from From Color (at the amount 0) towards To Color, which
it never reaches. Gamma only sets the floor of that ramp, $0.001^{1/\gamma}$: with To Color black, Gamma 1 fades
the rays to a thousandth, and a larger Gamma keeps their far end brighter.

Version 2 uses the structure of the powers to do the work in Steps passes instead of $N$ samples per pixel. Pass
$i$ averages the current image with a copy of itself transformed by $M^{1/2^{i+1}}$ and multiplied by the matching
color ratio. After the Steps passes, every combination of the halving amounts has been added once, which is the set
of the $N$ amounts $k/N$, each with its color. Each pass resamples an image that is already blurred, through a
transform close to the identity, so the output differs from the direct sum only by the rounding of the
interpolation, and the cost grows with Steps instead of $2^{\text{Steps}}$. The filter of each pass is evaluated at
the exact width and distance of each tap, widened where the pass scales the image down; Box weights each pixel by
how much of the footprint covers it.

Every intermediate image has a bounding box, the source's for the first one and the union of the previous box and
of its transformed copy for the next ones. With Black Outside, each image is black beyond its box; without, its edge
pixels repeat. Only the part of each image that the next pass reads for the render window is computed, and the
region of interest on the source is the part of the first image that the passes need.

On a host that renders with OpenCL, Metal or CUDA, version 2 makes the same passes on the GPU, within a relative
$10^{-5}$ of the CPU's result. Only the widest filters stay on the CPU, which is as fast for them.

Version 1 renders the same average directly: at each output pixel, it samples the source through each of the $N$
inverse transforms, filters each sample over its own footprint, and takes the mean, or with Max the largest. Its
colors are a power mean of From Color and To Color in the gamma space, as in the releases before version 2.

## Introduction

This document follows the code of [`GodRays.cpp`](GodRays.cpp) and of [`GodRaysPasses.h`](GodRaysPasses.h), which has
the passes of version 2; the render on the GPU is in [`GodRaysGPU.h`](GodRaysGPU.h) and
[`GodRaysKernels.h`](GodRaysKernels.h). It starts with the transform, since every other stage works with its fractional
powers, and continues with the colors of the intermediate images, which depend only on the amounts. The next sections
follow a version 2 render in the order it runs: the plan of the passes and of the regions to compute, the first image,
the passes themselves (with their sampling and filters), and the output. Version 1 comes after, as a variant of the same
average with another renderer. The regions that the host asks for (the region of definition and the regions of interest)
come next, since they reuse the plan. The last sections cover the edge cases, the cost, the render of version 2 on the
GPU, and the known differences from the reference host, and the references close the document. The figures are made by
[`doc/figures.py`](doc/figures.py), a standard-library Python script that reimplements the formulas on one row. It
writes each figure as an SVG, its source, and renders it with `rsvg-convert` to the PNG shown here.

```mermaid
flowchart LR
    params["Parameters"] --> tr["1. transform $$\ M\ $$ and its powers $$\ M^a$$"]
    params --> col["2. colors of the amounts $$\ k/N$$"]
    tr --> plan["3. plan: passes, boxes, regions"]
    src["Source"] --> img0["4. image 0: source times From Color"]
    plan --> img0
    img0 --> pass["5. pass $$\ i$$: average with its copy through $$\ M^{2^{-(i+1)}}$$"]
    col --> pass
    pass -- Steps times --> pass
    pass --> out["6. output: mask, mix, channels"]
    out --> dst["Output"]
    tr --> v1["7. version 1: $$\ N\ $$ samples per pixel"]
    col --> v1
    src --> v1
    v1 --> out
```

The graph shows the two renderers side by side. In version 2, the transform gives the inverse transform of each pass
and the plan, the colors give the ratio of each pass, and the passes run one after the other on an intermediate
buffer before the output stage. Version 1 takes the same transform and its own colors, and goes from the source to
the output in one pass over the pixels. [`renderInternalForBitDepth`](GodRays.cpp#L1517-L1554) picks the renderer by
the major version of the instance.

## 1. The transform and its fractional powers

Everything in GodRays is expressed with the fractional powers of one transform, so this is where the description
starts. [`getTransformParams`](GodRays.cpp#L813-L856) reads the parameters into a
[`GodRaysTransform`](GodRays.cpp#L713-L724): the center $c$, the translation $t$, the scale $(s_x, s_y)$, the
rotation $\theta$ (in degrees), the skews $(k_x, k_y)$ and their order. The full transform maps a point $x$ to

```math
M(x) = c + t + L\,(x - c),
```

where $L$ is the $2\times2$ linear part made of the scale, the rotation and the skews. Version 2 counts a negative
Scale as its absolute value, and a Scale whose magnitude is below $10^{-5}$ (0 included) as $10^{-5}$
([`kGodRaysScaleMin`](GodRays.cpp#L209)). The geometric interpolation of the scale has no limit at 0, since
every intermediate scale $s^{k/N}$ tends to 0 with $s$, so any floor is a choice; this one keeps the copies of a
Scale of 0 close to those of the reference renders (the last section says how close).

[`godRaysInterpolate`](GodRays.cpp#L729-L763) gives the linear part $L_a$ at the amount $a$: the scale $s^a$ along
each axis (geometric), the rotation $`a\,\theta`$ and the skews $`a\,k_x`$ and $`a\,k_y`$. Version 1 interpolates a Scale
of 0 or less linearly instead, as $`1 + (s - 1)\,a`$, so that its rays go through the light. The translation cannot be
interpolated linearly as well, because the copies would then drift away from the spiral or the zoom that the other
controls describe. The power $M^a$ of the transform above is

```math
M^a(x) = c + t_a + L_a\,(x - c), \qquad t_a = J(a)\,J(1)^{-1}\,t, \qquad J(a) = \int_0^a L_u\,\mathrm{d}u,
```

which is exact where $u \mapsto L_u$ is a one-parameter group (a rotation with a uniform scale, a scale alone, a skew
alone), and a smooth interpolation for the other combinations. Without rotation, scale or skew, $L_u$ is the
identity, $`J(a) = a\,I`$, and the translation grows linearly. [`godRaysLinearPartIntegral`](GodRays.cpp#L778-L799)
computes $J(a)$ with Simpson's rule over $n$ intervals, where
[`godRaysIntegralIntervals`](GodRays.cpp#L768-L774) takes 64 intervals per turn of the rotation, at least 64 and at
most 4096, since the integrand is smooth over each turn.
[`getFractionalTranslate`](GodRays.cpp#L865-L898) then solves for $`J(1)^{-1}\,t`$; $J(1)$ is the same for every
copy of a render, so it is cached. Where $J(1)$ is singular, which happens for whole turns without a scale, the
translation stays linear in $a$.

[`getInverseTransformCanonical`](GodRays.cpp#L902-L927) puts the pieces together and returns the inverse of $M^a$
(or $M^a$ itself with Invert), in canonical coordinates. The renderers turn it into pixel coordinates at the render
scale.

## 2. The colors of the intermediate images

Once the amounts are known, each one gets a color, and that color is what turns a blur into rays that fade. For one
component, with From Color $c_1$, To Color $c_2$ and Gamma $\gamma$, [`godRaysColor`](GodRaysPasses.h#L63-L70) gives
the color at the amount $t$ as

```math
f = \begin{cases} 0.001^{1/\gamma} & \gamma > 0 \\ 0 & \gamma \le 0 \end{cases}, \qquad
\bar c_j = \max(c_j, f), \qquad \mathrm{col}(t) = \bar c_1 \left(\frac{\bar c_2}{\bar c_1}\right)^{t}.
```

The colors go geometrically from From Color towards To Color, and since the amounts stop at $(N-1)/N$, the last
copy never quite reaches To Color. The figure below plots them for From Color 1, To Color 0 and three Gammas, with
Steps 5.

![The colors of the 32 intermediate images for three Gammas](doc/falloff.png)

With To Color 0, the floor $f$ replaces it, so Gamma only sets how dark the far end of the rays gets: a thousandth
for Gamma 1, about 3 % for Gamma 2. A Gamma of 0 or less takes the limit, a floor of 0.

Because the colors are geometric, the color of a sum of amounts is the product of the ratios:
$\mathrm{col}(a+b) / \mathrm{col}(0) = (\mathrm{col}(a)/\mathrm{col}(0)) \cdot (\mathrm{col}(b)/\mathrm{col}(0))$.
Version 2 relies on
this. [`godRaysPassColors`](GodRaysPasses.h#L567-L582) gives the color $\mathrm{col}(0)$ (From Color) that multiplies
the source, and for each pass $i$ the ratio $r_i = \mathrm{col}(2^{-(i+1)}) / \mathrm{col}(0)$ that multiplies its
transformed copy.

## 3. The plan: passes, boxes and regions

With the transform and the colors in hand, a version 2 render first decides what to compute.
[`renderRecursive`](GodRays.cpp#L1287-L1343) reads the parameters once
([`getRenderParams`](GodRays.cpp#L1231-L1271), into
[`GodRaysRenderParams`](GodRaysPasses.h#L546-L561)), including Black Outside, which a host that folds the edge
handling of upstream transforms may override ([`getBlackOutside`](GodRays.cpp#L1010-L1020)).

[`getPasses`](GodRays.cpp#L1192-L1214) gives the inverse transform $H_i$ of each pass $i = 0, \dots, S-1$, where
$S$ is the number of passes ([`getRecursiveSteps`](GodRays.cpp#L1218-L1227): Steps within $[0, 30]$): $H_i$ is the
inverse of $M^{2^{-(i+1)}}$ in pixels at the render scale, from the largest amount, $1/2$, to the smallest,
$1/2^S$. [`godRaysSourceBox`](GodRaysPasses.h#L793-L817) gives the box $B_0$ of the first image, the source's region
of definition, or, when the host attached a transform to the source, the box of the transformed source.

[`godRaysPlanRegions`](GodRaysPasses.h#L231-L285) then fills the [`GodRaysPlan`](GodRaysPasses.h#L216-L225) in two
sweeps. Forwards, the box of each image is the union of the previous box and of its image through the pass,
$B_{i+1} = B_i \cup M^{2^{-(i+1)}}(B_i)$: this is where image $i+1$ can be non-zero, or where its edge pixels are
defined without Black Outside. Backwards from the render window, the region $R_i$ of each image to compute is what
the next pass reads: the region $R_{i+1}$ itself, plus its image through $H_i$ grown by the reach of the filter,
projected on the box $B_i$, since beyond the box a pass reads the edge pixels or black. This keeps the work
proportional to the render window, and the region of interest on the source (section 8) is $R_0$.

## 4. The first image

The plan gives the region $R_0$ of the first image, which [`godRaysFillImage0`](GodRaysPasses.h#L588-L633) fills with
the source times From Color, $`I_0 = \mathrm{col}(0)\,\mathrm{Src}`$, in a float buffer
([`GodRaysBuffer`](GodRaysPasses.h#L74-L99)). The pixels are copied, black where the host gave an image smaller than
the region asked for. When the host attached a transform to the source, the source is filtered through its inverse
over the footprint, as version 1 samples it, so that the passes start from the image that this effect sees. Both
sample through [`godRaysSampleFootprint`](GodRaysSample.h#L40-L62): the filter of the footprint linearized at the
pixel's center, except Box under a perspective (an upstream CornerPin or Card3D), which integrates the bounding box of
the pixel's four corners projected into the source, the part of the source that the host fetches for the tile that
holds the pixel, so that a render in tiles gives the same image as a render in one piece.

## 5. The passes

The passes are the heart of version 2. Pass $i$ computes the next image over its region $R_{i+1}$
([`godRaysPass`](GodRaysPasses.h#L640-L702)):

```math
I_{i+1}(x) = \tfrac12 \left( I_i(x) + r_i\, I_i\!\left(H_i\, x\right) \right),
```

or, with Max, $`\max\!\left(I_i(x),\, r_i\, I_i(H_i\, x)\right)`$. With Black Outside, the first term is black beyond
the box $B_i$ and the second beyond the box of the transformed copy, the same rule at every edge; without, the
edge pixels of $B_i$ repeat.

Why this gives the average over the $N$ amounts can be seen by expanding the passes. Write $T_a$ for the operator
that transforms an image by $M^a$, so that $T_a T_b = T_{a+b}$, and $\mathrm{col}$ for the colors above. Each pass
applies $\tfrac12 (\mathrm{id} + r_i T_{2^{-(i+1)}})$, and the product of these $S$ factors is

```math
I_S = \prod_{i=0}^{S-1} \tfrac12\left(\mathrm{id} + r_i\,T_{2^{-(i+1)}}\right) I_0
= \frac{1}{N} \sum_{k=0}^{N-1} \frac{\mathrm{col}(k/N)}{\mathrm{col}(0)}\; T_{k/N}\, I_0
= \frac{1}{N} \sum_{k=0}^{N-1} \mathrm{col}(k/N)\; T_{k/N}\, \mathrm{Src},
```

since each $k$ has one set of binary digits, that is, one choice of the passes whose transform it takes. This is
exactly the average of version 1, except that each copy is resampled once per pass instead of once. The figure
below compares the two on one row, with linear interpolation: a light three pixels wide, the center at $x = 4$ and
a Scale of 3, so the rays go to the right.

![Version 1 and version 2 on one row](doc/passes.png)

The two curves are on top of each other: the largest difference is 0.0015, for a peak of 0.165, the effect of
interpolating an interpolated image. With Max, each pass keeps the larger of its two terms instead of their mean,
which gives the brightest of the copies, again up to the interpolation.

Each sample $`I_i(H_i\,x)`$ comes from [`godRaysSample`](GodRaysPasses.h#L462-L543), which filters the intermediate
image along the row of the output, the way a transform samples its source: the derivative $J$ of the sample position
over the output position gives the width of the footprint along the row and across it, and the taps of the Filter
parameter are laid out along the row and then across, on a line that follows the slope of the transformed row.
[`godRaysPassTaps`](GodRaysPasses.h#L324-L349) gives the taps along one axis: the filter's kernel evaluated at the exact
distance of each pixel center, widened by the width of the footprint where the pass scales the image down (up to 64
pixels). [`godRaysNearBox`](GodRaysPasses.h#L297-L310) moves a position far beyond the box to just beyond it, where
every tap reads the same edge pixel or black, so that the pixel indices stay small. Impulse takes the nearest pixel
along the row, then on the line across. With Deringing, the sum across for each tap along the row is clamped to the
range of the pixels it read, then the sum along the row to the range of those sums. A tap whose normalized weight is
below $10^{-8}$ is not read.

Box is not a kernel but a coverage: [`godRaysBoxTaps`](GodRaysPasses.h#L172-L199) weights each pixel $[j, j+1)$ by
the length of its overlap with the footprint $[f - w/2, f + w/2]$, where $f$ is the sample position and $w$ the
width of the footprint along the axis, and normalizes the weights. The two figures below compare the taps of
Impulse, Bilinear and Box at the same position, for a footprint half a pixel wide (the pass magnifies) and two pixels
wide (it scales down); the purple band is the footprint.

![The taps of Impulse, Bilinear and Box for a footprint half a pixel wide](doc/taps-magnified.png)

![The taps of Impulse, Bilinear and Box for a footprint two pixels wide](doc/taps-scaled-down.png)

Magnified, Box takes the pixel that holds the whole footprint, as Impulse does here, but it mixes two pixels as soon
as the footprint straddles their edge, so it is sharper than Bilinear and softer than Impulse. Scaled down, Box is
the box convolved with the pixel, a trapezoid, while Bilinear is a tent widened to the footprint. A footprint of
width 0 takes the pixel that contains the position.

## 6. The output

After the last pass, [`godRaysWriteOutput`](GodRaysPasses.h#L706-L748) writes the image $I_S$ over the render window:
black beyond its box with Black Outside, its edge pixels without. The result is then masked and mixed with the
source, and the channels that are not processed (the R, G, B and A checkboxes) are the source's.

## 7. Version 1

Version 1 renders the same average without passes, and its code path is separate. Its
[`setupAndProcess`](GodRays.cpp#L1072-L1187) builds the $N$ inverse transforms with
[`getTransformsV1`](GodRays.cpp#L1047-L1070), at most $2^{20}$ of them, composes them with the transform that the host
attached to the source ([`godRaysComposeWithSource`](GodRays.cpp#L1024-L1043)), and gives them to the processor
([`GodRaysProcessor`](GodRays.cpp#L304-L464)). With several transforms,
[`multiThreadProcessImagesSteps`](GodRays.cpp#L412-L446) samples the source through each one at every output pixel
([`sampleSource`](GodRays.cpp#L351-L377), which filters it over the footprint of that transform), multiplies the sample
by the color of that transform, and takes the mean, or with Max the largest; with a single transform,
[`multiThreadProcessImagesNoBlur`](GodRays.cpp#L393-L409) samples it once, without a color.
[`writePixel`](GodRays.cpp#L380-L390) does the mask, the mix and the channels.

The colors of version 1 ([`godRaysColorV1`](GodRays.cpp#L218-L258)) start from a geometric ramp between From
Color and To Color over its transforms, each color at least 0.001, and reinterpret it in the gamma space as a power
mean of From Color and To Color, as in the releases before version 2. For a Gamma near 0, the power mean is replaced
by its limit, the geometric mean, and an overflow is avoided by computing the mean relative to the larger color.

## 8. The region of definition and the regions of interest

The region of definition is the one that Transform3x3Plugin, the base class, computes for a directional blur: the
source's region swept by the transforms of the amounts from 0 to 1, with the margins of the filter where Black
Outside is on. In version 2, [`getRegionsOfInterest`](GodRays.cpp#L1436-L1515) asks for the region $R_0$ of the plan
of section 3 for the region of interest, one pixel larger (for a transform that the host may attach to the source),
over both a frame and a field, since the field is not known there. With a mask, a Mix below 1 or some channels
only, the region of interest is added, since the output mixes with the source there. Version 1 asks for what its
transforms read, through the base class.

## Edge cases

The parameters have a few values where the general rules above need a decision, and each is listed here with what
the plug-in does.

- **A Scale of 0 or below $10^{-5}$** (version 2): $10^{-5}$, interpolated geometrically, as section 1 explains. A
  negative Scale counts as its absolute value.
- **A Scale of 0 or less** (version 1): the scale is interpolated linearly, $1 - a$ for 0, so the rays go to the
  center (a negative Scale goes through it), and the full transform, only used for the regions, keeps a scale of
  $10^{-4}$ so that it stays invertible.
- **A Steps of 0 or less**: no pass, so the output is the source times From Color (version 1 passes the source
  through). A Steps above 30 renders as 30 passes in version 2 (the amounts below $10^{-9}$ are identities up to
  rounding), and version 1 renders at most $2^{20}$ transforms.
- **An identity transform**: every intermediate image is the source, so the output is the source times the mean of
  the colors (with Max, the largest); the effect is an identity only when the colors are 1
  ([`isIdentity`](GodRays.cpp#L640-L708)).
- **A transform that sends a point behind the camera or to infinity**: the sample is black; a box whose corner goes
  there, or beyond the int range, is replaced by the box it came from, and a pass whose region cannot be computed
  samples nothing.
- **A NaN position**: black. A NaN color is the floor of the colors.
- **Black Outside off**: each intermediate image repeats its edge pixels beyond its box, as the source would with a
  transform that extends the edges. On a host that folds the edge handling of upstream transforms, the folded Black
  Outside or Extend Edges replaces this effect's.
- **A field render**: the transforms are in field pixels (half the rows), and the regions of interest cover both a
  frame and a field.

## Cost

Version 2 runs $S$ passes over regions slightly larger than the render window, each pixel reading one transformed sample
whose taps grow with the width of the footprint: the cost is about $S$ times the area times the taps, and it does not
depend on how far the rays reach. Version 1 reads $N = 2^S$ filtered samples of the source at each output pixel, so it
doubles with each step, and a small Scale makes each sample a wide footprint. On a 1920×1080 RGBA float image with Steps
5, Cubic and Black Outside, a Scale of 0 takes 0.10 s in version 2 against 0.26 s in version 1, and a Scale of 0.5 takes
0.08 s against 0.20 s, with 8 threads on an Apple M5 Pro. Without Black Outside, a Scale of 0 is much slower (18 s),
because every pixel of the first pass then averages the widest footprint. The intermediate buffers hold two float images
of the largest region, and $J(1)$ is computed once per render.

## On the GPU

On a host that renders with OpenCL, Metal or CUDA, version 2 runs the same render on the GPU, for all its parameters
but the widest filters, which stay on the CPU (see the cost cap below). Its passes suit a GPU: each pixel of a pass reads the
previous image at its own position and around one transformed position, and writes nothing else. Version 1 stays on the
CPU: each of its output pixels reads up to $2^{20}$ filtered samples, and it is only there for old projects. The kernels
are written in the dialect of SupportExt's GPU layer ([SupportExt/doc/gpu-layer.md](../SupportExt/doc/gpu-layer.md)),
one source that is OpenCL C, the Metal Shading Language, CUDA C++, and C++ for the tests. OpenCL and Metal compile it
when the plug-in first renders with it. For CUDA, the build of the plug-in compiles it, with clang, into PTX, NVIDIA's
portable assembly, which the driver then translates for its GPU. CUDA is a build option (`OFXMISC_GPU_CUDA`, not on
macOS): a plug-in built without it has no CUDA kernels, and doesn't declare CUDA to the host.

```mermaid
flowchart LR
    cpu["CPU, in double: transforms, colors, plan"] --> img0["image 0, into buffer A"]
    img0 --> pass["pass: read A, write B, swap"]
    pass -- Steps times --> pass
    pass --> out["output: mask, mix, channels"]
```

The transforms, the colors and the plan of sections 1 to 3 are a handful of matrices, ratios and boxes per render. They
stay on the CPU, in double, and [`GodRaysGPU.h`](GodRaysGPU.h) turns them into the parameters of the kernels. Three
kernels do the rest, each the twin of a function of the CPU render. [`godRaysGPUImage0`](GodRaysKernels.h#L138-L172)
makes the first image, a copy times From Color, or a filtered read where the host attached a transform to the source.
[`godRaysGPUPass`](GodRaysKernels.h#L375-L413) makes one pass, over the region that the plan gives it.
[`godRaysGPUOutput`](GodRaysKernels.h#L418-L450) masks, mixes and writes the output.
[`renderGPU`](GodRays.cpp#L1349-L1414) launches them in that order.

The memory does not depend on Steps: two float images over the smallest rectangle that contains all the regions, which
the passes read and write in turn.

A GPU that also draws the screen must not be held by one long launch, and a pass that scales down can read a hundred
thousand pixels for each of its own, since the widened filter spans up to 258 pixels along each axis. The regions are
thus cut into bands of rows, or of parts of rows, that read at most $2^{27}$ pixels each
([`godRaysGPUPassBands`](GodRaysGPU.h#L263-L286)). The longest launches took about 0.1 s on the Apple M5 Pro of the
table below, and up to 0.3 s on an NVIDIA Tesla T4. Windows resets a GPU that is held for 2 s, so a GPU about 7 times
slower than the T4 could be reset by the widest filters. This is an estimate, since no such GPU was measured. Smaller
bands would hardly be shorter, and much slower: a band also needs thousands of pixels, or most of the GPU's cores wait.
For the widest filters, both can't hold at once. A render with a pass whose pixels read more than $2^{15}$ pixels each
([`godRaysGPUCanRender`](GodRaysGPU.h#L170-L182)) is therefore refused before it launches anything, and the host renders
it on the CPU, which is as fast there on the M5 Pro: at the cap, 0.76 s on the GPU and 0.65 s with 8 CPU threads for a
240×135 image with Mitchell, Deringing and a rotation. This cost cap is reached by the filters of radius 2 (Keys, Simon,
Rifman, Mitchell, Parzen and Notch) when a pass widens them by more than about 45 along both axes, that is for a Scale
below about 0.0005. The passes are submitted without waiting for the GPU, so an abort only stops the ones that are not
submitted yet.

The GPU has no double, so the precision needs care. The CPU computes the positions, the widths of the filters and the
sums in double, and stores each image in float. The kernels compute them as pairs of floats, about 48 bits, round each
normalized weight and each stored value once to float, and handle a sum that overflows, or that meets an infinity or a
NaN, so that it ends in the same kind of value as the CPU's sum. The color ratio of a pass may be beyond the float
range, when a color is very small, so it is passed as a pair of floats and a power of two. The result is within a
relative $10^{-5}$ of the CPU render, or $10^{-6}$ for small values, with NaN and the infinities at the same pixels,
except at the ties described below. The [functional test](../tests/godrays/functional/gpu_kernels.cpp), which runs the
kernels as C++ against the CPU's passes over every filter and option, finds at most a third of that tolerance (for
images with very large values, the tolerance is relative to the largest value of the image, which the sums also
contain). A render on one device always gives the same result, because no kernel sums across pixels.

Rounding matters more where it decides whether a pixel is read. A tap at a zero of the filter's kernel, for instance on
the row of a Center at the middle of a pixel, has a weight that is 0 or a rounding residue, and Deringing, a NaN or an
infinity would make the difference visible. Both renders therefore take a normalized weight below $10^{-8}$ as 0
([`kGodRaysMinWeight`](GodRaysPasses.h#L317)). Such ties remain in the first image, when the host attached a transform
to the source: a Transform of scale 3 before GodRays puts many positions at the center of a source pixel, where rounding
chooses a side. With Mitchell and Deringing, the range then comes from the pixel's left or right neighbor, and the two
renders can differ by up to a ninth of the source's range. With any filter but Impulse, a NaN or an infinity in a
neighbor may also count in one render and not in the other. The functional test checks that each such difference is the
other side of a tie, and that only the tied pixels differ.

The table gives the time of a render of a 1920×1080 RGBA float image with 5 passes, by the test host hostDemo, on an
Apple M5 Pro: the CPU with 8 threads, and the GPU with Metal. The GPU times include the copies of the source and of the
output between the host and the GPU, which are most of the 25 ms without a pass, and which a host that keeps its images
on the GPU does not make.

| Parameters | CPU | GPU, with the copies |
| --- | ---: | ---: |
| Steps 0 (no pass) | 18 ms | 25 ms |
| Scale 0.5, Impulse | 36 ms | 37 ms |
| Scale 0.5, Box | 72 ms | 47 ms |
| Scale 0.5, Cubic | 80 ms | 47 ms |
| Scale 2, Cubic | 79 ms | 45 ms |
| Scale 0.5, Rotate 20, Mitchell | 182 ms | 95 ms |
| Scale 0.5, Rotate 20, Mitchell, Deringing | 299 ms | 109 ms |
| Scale 0.5, Rotate 20, Mitchell, Steps 10 | 348 ms | 157 ms |
| Scale 0.01, Mitchell, Black Outside off | 2.2 s | 0.64 s |
| Scale 0, Cubic, Black Outside off | 18 s | 6.8 s |

The two last rows are among the most expensive renders: without Black Outside, every pixel of the first pass averages a
wide footprint. The first render also waits for the driver to build the kernels. That takes about 1 s with Metal, but
about 11 s with NVIDIA's OpenCL driver on a Tesla T4, which then keeps the result on disk for the next sessions.

## Known differences from the reference host

Version 2 matches the reference renders of ramps and dots to about $10^{-3}$, and the tests compare it at that
tolerance, except in the cases below, where the difference is a choice.

- **Filter precision.** The reference's renders match filters read from a table with a step of $1/64$ pixel, each
  tap's distance rounded to the table and a filter widened by a rounded number of entries per pixel, with a
  Mitchell of $B = C = 0.33$. GodRays evaluates each kernel at the exact distance and width (and its Mitchell has
  $B = C = 1/3$, the value that Mitchell and Netravali (1988) [[1]](#ref-1) recommend), which gives differences
  from $8\times10^{-4}$ to $2\times10^{-3}$ on a ramp, and up to $6\times10^{-3}$ where a Scale of 0.5 widens the
  filters.
- **Where the rays leave the image.** GodRays applies one rule at every edge: with Black Outside, each term of a
  pass is black beyond its own box. GodRays and the reference differ along the edges of the copies: in the strip
  along the frame's edges where a Scale below 1 shrinks the copies, or a Rotate of 180 degrees or more turns them
  away, and in a strip along the first columns and the top rows of a translation. A single pass agrees within the
  filter precision above. The reference renders of scales and rotations match a model in which each pass's
  transformed copy covers the transform of the previous image's box grown by 3 pixels, the next image's box is the
  union of the two, and the previous image's edge pixels repeat over it, so that the source's edge pixels leak
  outside it, and back into the frame through the next passes. The `GODRAYS_NK_COMPAT` build (off by default)
  follows that model, which matches the reference renders of scales and rotations within $1.6\times10^{-2}$
  ($3.2\times10^{-2}$ at a Scale of exactly 0, where each copy shrinks to a few pixels), but doesn't explain those
  of a translation without a rotation or a scale. Inside the image, the renders agree.
- **A Gamma of 0.** The reference renders as if every intermediate image were drawn in the color 1, ignoring From
  Color and To Color, while a Gamma of 0.01 renders the geometric ramp. GodRays takes the limit as Gamma tends to
  0, a ramp with a floor of 0, so the color parameters keep working.
- **A Steps of 0 or less.** The reference renders the source unchanged, ignoring From Color, although its
  documentation multiplies the single image by From Color. GodRays renders the source times From Color.
- **A Scale of 0.** GodRays renders it as a Scale of $10^{-5}$, so the copies of the first passes shrink to almost
  a point, and each pass widens its filter to the footprint of its copy, up to 64 pixels. The reference renders are
  closer to a narrower limit on that width: the values differ by up to $1.6\times10^{-2}$ a few pixels from the
  light, and by less than $8\times10^{-3}$ elsewhere.

## References

- <a id="ref-1"></a>[1] D. P. Mitchell, A. N. Netravali, "Reconstruction filters in computer graphics", Computer Graphics (Proceedings of SIGGRAPH 88), 22(4):221-228, 1988. <https://doi.org/10.1145/54852.378514>
