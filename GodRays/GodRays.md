# GodRays: rays from a light by averaging transformed copies

## TL;DR

GodRays averages an image over a range of transforms that go from no transform to a full one: scaled about a light
position, the copies streak away from it as crepuscular rays, and translated or rotated, they make a directional or a
spin blur. Each copy is darkened from From Color towards To Color as it gets further along the range. Version 2 builds
the $2^{\text{Steps}}$ copies in Steps passes, each averaging the previous image with a transformed copy of itself;
version 1, kept for old projects, samples the source through every transform at each output pixel.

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

Version 1 renders the same average directly: at each output pixel, it samples the source through each of the $N$
inverse transforms, filters each sample over its own footprint, and takes the mean, or with Max the largest. Its
colors are a power mean of From Color and To Color in the gamma space, as in the releases before version 2.

## Introduction

This document follows the code of [`GodRays.cpp`](GodRays.cpp). It starts with the transform, since every other stage
works with its fractional powers, and continues with the colors of the intermediate images, which depend only on the
amounts. The next sections follow a version 2 render in the order it runs: the plan of the passes and of the regions
to compute, the first image, the passes themselves (with their sampling and filters), and the output. Version 1 comes
after, as a variant of the same average with another renderer. The regions that the host asks for (the region of
definition and the regions of interest) come next, since they reuse the plan. The last sections cover the edge cases,
the cost, a port to the GPU, and the known differences from the reference host, and the references close the document.
The figures are made by [`doc/figures.py`](doc/figures.py), a standard-library Python script that reimplements the
formulas on one row. It writes each figure as an SVG, its source, and renders it with `rsvg-convert` to the PNG shown
here.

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
the output in one pass over the pixels. [`renderInternalForBitDepth`](GodRays.cpp#L2121-L2158) picks the renderer by
the major version of the instance.

## 1. The transform and its fractional powers

Everything in GodRays is expressed with the fractional powers of one transform, so this is where the description
starts. [`getTransformParams`](GodRays.cpp#L805-L848) reads the parameters into a
[`GodRaysTransform`](GodRays.cpp#L705-L716): the center $c$, the translation $t$, the scale $(s_x, s_y)$, the
rotation $\theta$ (in degrees), the skews $(k_x, k_y)$ and their order. The full transform maps a point $x$ to

```math
M(x) = c + t + L\,(x - c),
```

where $L$ is the $2\times2$ linear part made of the scale, the rotation and the skews. Version 2 counts a negative
Scale as its absolute value, and a Scale whose magnitude is below $10^{-5}$ (0 included) as $10^{-5}$
([`kGodRaysScaleMin`](GodRays.cpp#L198)). The geometric interpolation of the scale has no limit at 0, since
every intermediate scale $s^{k/N}$ tends to 0 with $s$, so any floor is a choice; this one keeps the copies of a
Scale of 0 close to those of the reference renders (the last section says how close).

[`godRaysInterpolate`](GodRays.cpp#L721-L755) gives the linear part $L_a$ at the amount $a$: the scale $s^a$ along
each axis (geometric), the rotation $`a\,\theta`$ and the skews $`a\,k_x`$ and $`a\,k_y`$. Version 1 interpolates a Scale
of 0 or less linearly instead, as $`1 + (s - 1)\,a`$, so that its rays go through the light. The translation cannot be
interpolated linearly as well, because the copies would then drift away from the spiral or the zoom that the other
controls describe. The power $M^a$ of the transform above is

```math
M^a(x) = c + t_a + L_a\,(x - c), \qquad t_a = J(a)\,J(1)^{-1}\,t, \qquad J(a) = \int_0^a L_u\,\mathrm{d}u,
```

which is exact where $u \mapsto L_u$ is a one-parameter group (a rotation with a uniform scale, a scale alone, a skew
alone), and a smooth interpolation for the other combinations. Without rotation, scale or skew, $L_u$ is the
identity, $`J(a) = a\,I`$, and the translation grows linearly. [`godRaysLinearPartIntegral`](GodRays.cpp#L770-L791)
computes $J(a)$ with Simpson's rule over $n$ intervals, where
[`godRaysIntegralIntervals`](GodRays.cpp#L760-L766) takes 64 intervals per turn of the rotation, at least 64 and at
most 4096, since the integrand is smooth over each turn.
[`getFractionalTranslate`](GodRays.cpp#L857-L890) then solves for $`J(1)^{-1}\,t`$; $J(1)$ is the same for every
copy of a render, so it is cached. Where $J(1)$ is singular, which happens for whole turns without a scale, the
translation stays linear in $a$.

[`getInverseTransformCanonical`](GodRays.cpp#L894-L919) puts the pieces together and returns the inverse of $M^a$
(or $M^a$ itself with Invert), in canonical coordinates. The renderers turn it into pixel coordinates at the render
scale.

## 2. The colors of the intermediate images

Once the amounts are known, each one gets a color, and that color is what turns a blur into rays that fade. For one
component, with From Color $c_1$, To Color $c_2$ and Gamma $\gamma$, [`godRaysColor`](GodRays.cpp#L208-L232) gives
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
this. [`godRaysPassColors`](GodRays.cpp#L1697-L1712) gives the color $\mathrm{col}(0)$ (From Color) that multiplies
the source, and for each pass $i$ the ratio $r_i = \mathrm{col}(2^{-(i+1)}) / \mathrm{col}(0)$ that multiplies its
transformed copy.

## 3. The plan: passes, boxes and regions

With the transform and the colors in hand, a version 2 render first decides what to compute.
[`renderRecursive`](GodRays.cpp#L1964-L2027) reads the parameters once
([`getRenderParams`](GodRays.cpp#L1881-L1920), into
[`GodRaysRenderParams`](GodRays.cpp#L1677-L1691)), including Black Outside, which a host that folds the edge
handling of upstream transforms may override ([`getBlackOutside`](GodRays.cpp#L1001-L1011)).

[`getPasses`](GodRays.cpp#L1639-L1661) gives the inverse transform $H_i$ of each pass $i = 0, \dots, S-1$, where
$S$ is the number of passes ([`getRecursiveSteps`](GodRays.cpp#L1665-L1674): Steps within $[0, 30]$): $H_i$ is the
inverse of $M^{2^{-(i+1)}}$ in pixels at the render scale, from the largest amount, $1/2$, to the smallest,
$1/2^S$. [`godRaysSourceBox`](GodRays.cpp#L1925-L1949) gives the box $B_0$ of the first image, the source's region
of definition, or, when the host attached a transform to the source, the box of the transformed source.

[`godRaysPlanRegions`](GodRays.cpp#L1339-L1393) then fills the [`GodRaysPlan`](GodRays.cpp#L1324-L1333) in two
sweeps. Forwards, the box of each image is the union of the previous box and of its image through the pass,
$B_{i+1} = B_i \cup M^{2^{-(i+1)}}(B_i)$: this is where image $i+1$ can be non-zero, or where its edge pixels are
defined without Black Outside. Backwards from the render window, the region $R_i$ of each image to compute is what
the next pass reads: the region $R_{i+1}$ itself, plus its image through $H_i$ grown by the reach of the filter,
projected on the box $B_i$, since beyond the box a pass reads the edge pixels or black. This keeps the work
proportional to the render window, and the region of interest on the source (section 8) is $R_0$.

## 4. The first image

The plan gives the region $R_0$ of the first image, which [`godRaysFillImage0`](GodRays.cpp#L1718-L1763) fills with
the source times From Color, $`I_0 = \mathrm{col}(0)\,\mathrm{Src}`$, in a float buffer
([`GodRaysBuffer`](GodRays.cpp#L1182-L1207)). The pixels are copied, black where the host gave an image smaller than
the region asked for. When the host attached a transform to the source, the source is filtered through its inverse
over the footprint, as version 1 samples it, so that the passes start from the image that this effect sees. Both
sample through [`godRaysSampleFootprint`](GodRaysSample.h#L40-L62): the filter of the footprint linearized at the
pixel's center, except Box under a perspective (an upstream CornerPin or Card3D), which integrates the bounding box of
the pixel's four corners projected into the source, the part of the source that the host fetches for the tile that
holds the pixel, so that a render in tiles gives the same image as a render in one piece.

## 5. The passes

The passes are the heart of version 2. Pass $i$ computes the next image over its region $R_{i+1}$
([`godRaysPass`](GodRays.cpp#L1770-L1832)):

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

Each sample $`I_i(H_i\,x)`$ comes from [`godRaysSample`](GodRays.cpp#L1554-L1635), which filters the intermediate
image along the row of the output, the way a transform samples its source: the derivative $J$ of the sample
position over the output position gives the width of the footprint along the row and across it, and the taps of
the Filter parameter are laid out along the row and then across, on a line that follows the slope of the
transformed row. [`godRaysPassTaps`](GodRays.cpp#L1425-L1441) gives the taps along one axis: the filter's kernel
evaluated at the exact distance of each pixel center, widened by the width of the footprint where the pass scales
the image down (up to 64 pixels). [`godRaysNearBox`](GodRays.cpp#L1406-L1419) moves a position far beyond the box
to just beyond it, where every tap reads the same edge pixel or black, so that the pixel indices stay small.
Impulse takes the nearest pixel along the row, then on the line across. With a clamping filter, the result is
clamped to the range of the pixels read.

Box is not a kernel but a coverage: [`godRaysBoxTaps`](GodRays.cpp#L1280-L1307) weights each pixel $[j, j+1)$ by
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

After the last pass, [`godRaysWriteOutput`](GodRays.cpp#L1836-L1877) writes the image $I_S$ over the render window:
black beyond its box with Black Outside, its edge pixels without. The result is then masked and mixed with the
source, and the channels that are not processed (the R, G, B and A checkboxes) are the source's.

## 7. Version 1

Version 1 renders the same average without passes, and its code path is separate. Its
[`setupAndProcess`](GodRays.cpp#L1063-L1177) builds the $N$ inverse transforms with
[`getTransformsV1`](GodRays.cpp#L1038-L1061), at most $2^{20}$ of them, composes them with the transform that the host
attached to the source ([`godRaysComposeWithSource`](GodRays.cpp#L1015-L1034)), and gives them to the processor
([`GodRaysProcessor`](GodRays.cpp#L325-L484)). With several transforms,
[`multiThreadProcessImagesSteps`](GodRays.cpp#L432-L466) samples the source through each one at every output pixel
([`sampleSource`](GodRays.cpp#L372-L398), which filters it over the footprint of that transform), multiplies the sample
by the color of that transform, and takes the mean, or with Max the largest; with a single transform,
[`multiThreadProcessImagesNoBlur`](GodRays.cpp#L413-L429) samples it once, without a color.
[`writePixel`](GodRays.cpp#L401-L410) does the mask, the mix and the channels.

The colors of version 1 ([`godRaysColorV1`](GodRays.cpp#L239-L279)) start from a geometric ramp between From
Color and To Color over its transforms, each color at least 0.001, and reinterpret it in the gamma space as a power
mean of From Color and To Color, as in the releases before version 2. For a Gamma near 0, the power mean is replaced
by its limit, the geometric mean, and an overflow is avoided by computing the mean relative to the larger color.

## 8. The region of definition and the regions of interest

The region of definition is the one that Transform3x3Plugin, the base class, computes for a directional blur: the
source's region swept by the transforms of the amounts from 0 to 1, with the margins of the filter where Black
Outside is on. In version 2, [`getRegionsOfInterest`](GodRays.cpp#L2040-L2119) asks for the region $R_0$ of the plan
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
  ([`isIdentity`](GodRays.cpp#L632-L700)).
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

Version 2 runs $S$ passes over regions slightly larger than the render window, each pixel reading one transformed
sample whose taps grow with the width of the footprint: the cost is about $S$ times the area times the taps, and it
does not depend on how far the rays reach. Version 1 reads $N = 2^S$ filtered samples of the source at each output
pixel, so it doubles with each step, and a small Scale makes each sample a wide footprint. On a 1920×1080 image with
Steps 5, a Scale of 0 took 1.4 s in version 2 against 11 s in version 1, and a Scale of 0.5 took 1.4 s against 2.4 s
(on the machine used for the tests, with the same filter). The intermediate buffers hold two float images of the
largest region, and $J(1)$ is computed once per render.

## Porting to the GPU

The [cost](#cost) of version 2 is $S$ passes over regions close to the render window, and every pass is a gather: each
output pixel of a pass reads the previous image at its own position and at one transformed position, and nothing else.
That is the best case for a GPU, so a port is possible, and it is worth it for version 2, whose passes are all of its
cost and run the same arithmetic at every pixel. Version 1 is a poor fit and not worth porting: each output pixel
reads $N = 2^S$ filtered samples, up to $2^{20}$, so the GPU would only make a slow renderer faster for old projects,
and it would double the code to keep in step with the CPU.

```mermaid
flowchart LR
    cpu["CPU: transform, colors, plan"] --> img0["image 0 into buffer A"]
    img0 --> pass["pass: read A, write B, swap"]
    pass -- Steps times --> pass
    pass --> out["output: mask, mix, channels"]
```

The first three stages stay on the CPU: [`getPasses`](GodRays.cpp#L1639-L1661),
[`godRaysPassColors`](GodRays.cpp#L1697-L1712) and [`godRaysPlanRegions`](GodRays.cpp#L1339-L1393) compute a handful
of matrices, ratios and boxes per render, in double, and the GPU only needs their results as constants: for each pass,
the $3\times3$ inverse transform $H_i$, the ratio $r_i$, the boxes $B_i$ and the region $R_{i+1}$ to compute. The
first image ([`godRaysFillImage0`](GodRays.cpp#L1718-L1763)) is one thread per pixel, a copy times From Color, or a
filtered read through the inverse of a transform that the host attached to the source. Each pass
([`godRaysPass`](GodRays.cpp#L1770-L1832)) is one thread per pixel of $R_{i+1}$, reading buffer A and writing buffer
B, and the two float buffers of the CPU code become two device buffers or textures, swapped after each pass: $S + 2$
dispatches in all, with no intermediate image beyond those two. A pass reads its pixel once and its transformed sample
through [`godRaysSample`](GodRays.cpp#L1554-L1635), whose taps, computed per pixel from the derivative $J$, cover up
to 64 pixels along each axis where the pass scales down. Neighbouring threads read neighbouring pixels, since $H_i$ is
close to the identity, so the reads are cache-friendly without shared-memory tiles; a tile would only help the widest
footprints. The output ([`godRaysWriteOutput`](GodRays.cpp#L1836-L1877)) is one more per-pixel pass, or it can be
folded into the last one.

The precision needs are those of the CPU code, which already keeps its images in float. The transforms are built in
double on the CPU and only their float values reach the GPU; positions of a few thousand pixels keep better than
$10^{-3}$ pixel in float, well below the tolerance of the tests. The kernel's taps and the sums are float too. No pass
needs atomics, so the result is deterministic on one device; it differs from the CPU only by the order and the fusion
of float operations. The NaN rule of the passes (a NaN position is black) relies on a comparison that fast-math
compilers remove: the kernels must be built without CUDA's `--use_fast_math`, with Metal's fast math turned off (it is
on by default in the Metal compiler), and without OpenCL's `-cl-fast-relaxed-math` or `-cl-finite-math-only`.

Of the four APIs, OpenGL fits this plug-in with the least code: each pass is a fragment shader drawn over $R_{i+1}$
into a float framebuffer, reading the previous texture with `texelFetch` (OpenGL 3.0), and the swap is a change of
framebuffer. No pass needs compute shaders, which OpenGL only has from 4.3, beyond the 4.1 of macOS. CUDA, Metal and
OpenCL take the same kernel as a compute dispatch over buffers. In every API, the sampling must stay the plug-in's
own: the hardware bilinear filter of a texture sampler computes its weights in fixed point, with as few as 8 bits of
fraction, and it knows neither the plug-in's kernels nor its widening, so the kernel reads exact pixels and weights
them itself, and Black Outside and the repeated edges are explicit tests against the box rather than sampler address
modes. The kernel is plain arithmetic on floats, so one source in a C subset, with a few macros for the address spaces
and the thread index, can serve CUDA, OpenCL C and the Metal Shading Language; GLSL needs its own small wrapper around
the same functions. OpenGL is the API to target first, since this repository already builds OpenGL renders (Shadertoy)
and it needs no new build dependency, and Metal next, for macOS hosts that offer only the buffer APIs.

On the OFX side, the plug-in declares the APIs it was built with on its descriptor:
`kOfxImageEffectPropOpenGLRenderSupported` ("true", never "needed"), `kOfxImageEffectPropCudaRenderSupported` with
`kOfxImageEffectPropCudaStreamSupported`, `kOfxImageEffectPropMetalRenderSupported` and
`kOfxImageEffectPropOpenCLRenderSupported`, all from OFX 1.5. In a render action, the host says which one it chose
with `kOfxImageEffectPropOpenGLEnabled`, `kOfxImageEffectPropCudaEnabled`, `kOfxImageEffectPropMetalEnabled` or
`kOfxImageEffectPropOpenCLEnabled`, and passes the queue to use in `kOfxImageEffectPropCudaStream`,
`kOfxImageEffectPropMetalCommandQueue` or `kOfxImageEffectPropOpenCLCommandQueue`; the plug-in enqueues its passes
there and does not wait for them. With OpenGL, the images are textures (`kOfxImageEffectPropOpenGLTextureIndex` and
`kOfxImageEffectPropOpenGLTextureTarget`), and the shader programs are built in `kOfxActionOpenGLContextAttached` and
freed in `kOfxActionOpenGLContextDetached`. The CPU path stays, and `kOfxImageEffectPropCPURenderSupported` (OFX
1.5.1) stays at its default, "true": it is the render on hosts without these APIs, OFX 1.4 hosts among them, which
never set the enabled properties. Version 1 has a descriptor of its own, which declares no GPU API and keeps rendering
on the CPU. Natron's 2.6 branch renders OFX plug-ins with Metal, CUDA, OpenCL and OpenGL, tried in that order when a
plug-in supports several, and on the CPU otherwise. The plug-in has no OpenGL render today, so there is nothing to
reuse but the plumbing of the plug-ins that have one.

The port is of medium size: one kernel for the first image, one for the passes with the five filters, and one for the
output, plus the OFX plumbing of each API and its tests against the CPU renders. The order is the pass kernel with
Bilinear first, since it is all of the cost, then the other filters, Max and the edge rules, then the first image with
a transform attached to the source, and the output last.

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
