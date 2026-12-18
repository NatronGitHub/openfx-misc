# BlurCImg, ErodeBlurCImg and their family: the algorithms

## TL;DR

One source file, [CImgBlur.cpp](CImgBlur.cpp), implements ten plug-ins, all built on a separable blur:
Blur, Laplacian, Sharpen, Soften, ChromaBlur, Bloom, ErodeBlur, EdgeExtend, EdgeDetect and EdgeDetectWrapper. The current versions
blur with a FIR Gaussian or with Box, Triangle and Quadratic filters sampled at the pixels. Above a size of Quality
pixels, the blur runs on a copy of the image reduced by an integer factor, and the result is enlarged again.
ErodeBlur turns that blur into an erosion or a dilation of a mask: it remaps the blurred values between two
thresholds that depend on the size.

## Summary

Every plug-in of the family starts from the same operation: a blur along x, then along y, with a size in pixels
for each axis. Version 5 of Blur, Laplacian, Sharpen and Soften (and ErodeBlur 5, which uses it alone) has the
*FIR Gaussian*. This Gaussian kernel is sampled at the pixel centres and cropped at 1.5 times its size, and its
size is its full width at half maximum. The older filters remain: CImg's recursive Gaussian and quasi-Gaussian,
and the Box filter applied one, two or three times for Box, Triangle and Quadratic. With a Quality parameter,
Blur 5 replaces the iterated boxes by kernels sampled from the continuous Box, Triangle and Quadratic filters,
which have any width, not only odd whole numbers of pixels.

Large blurs are costly at full resolution: a kernel of size $s$ reads about $3s$ pixels per output pixel. The
Quality parameter $Q$ bounds that cost. When $`s \gt Q`$, each line is reduced by the factor $f = \lceil s/Q \rceil$,
averaging blocks of $f$ pixels aligned on the multiples of $f$. The reduced line is blurred by the filter of size
$s/f$, which is at most $Q$ pixels wide, and the result is enlarged back by linear interpolation at the pixel
centres. The blocks are aligned in image coordinates, so the result does not depend on how the host tiles the
render. The enlargement samples the centre of each pixel, so the result is not shifted.

ErodeBlur 5 erodes (a positive size) or dilates (a negative size) a mask. It blurs the mask with the FIR Gaussian of
size $r + \max(r, 1)$, where $r$ is the radius in pixels, then maps a low threshold $t_0$ to 0 and a high one
$t_1$ to 1, and clamps. The thresholds come from a fitted law in $1/r$ for $`r \gt 1`$, and from a rational law for
the partial erosions below one pixel. A continuity term makes the two laws meet at $r = 1$. The Blur parameter
moves the high threshold, from a sharp edge at 0 to a soft one at 1. The x and y sizes may differ. When their
signs differ, only the larger one is applied, and an axis of size 0 is not blurred at all.

Around these stages, the plug-ins compute the region of interest (the margin that the blur reads) and the region
of definition (how far it spreads, with Expand RoD), and may crop the result to the project format. The other
plug-ins combine the blurred image with the source: Laplacian subtracts it, Sharpen and Soften add or remove a
limited multiple of the difference, ChromaBlur blurs only the chromaticity, Bloom averages blurs of growing
sizes, and EdgeExtend merges successive blurs under the image.

## Introduction

This document follows a render through the code, so each section relies only on the ones before it. It starts
with the [plug-ins and their versions](#1-the-plug-ins-and-their-versions), which decide the path a render takes.
The [sizes and kernels](#2-sizes-and-kernels) section defines the filters. The
[Quality reduction](#3-the-quality-reduction) section shows how a large blur becomes a small one on a reduced
image. The [boundaries](#4-boundaries-and-the-source-region) section says what the blur reads outside the image,
and the [regions](#5-regions-of-interest-and-of-definition) section says how far it reads and spreads. The
[combinations](#6-what-each-plug-in-does-with-the-blur) section then covers the rest of the render for each
plug-in. ErodeBlur adds its own stages, so its [geometry, thresholds and remap](#7-erodeblur) get a section of
their own. The document ends with the [edge cases](#8-edge-cases), the [cost](#9-cost), what a
[port to the GPU](#10-porting-to-the-gpu) would take, and the
[known differences from the reference host](#11-known-differences-from-the-reference-host). The works cited are
listed in the [references](#references).

The illustrations are drawn by [doc/figures.py](doc/figures.py) (`python3 doc/figures.py`, which needs
`rsvg-convert`). It applies the formulas of the code to one line of pixels, writes each figure as SVG in `doc/`,
and renders the PNG shown here from it.

## 1. The plug-ins and their versions

The plug-ins share one class, `CImgBlurPlugin`, and differ by an enumeration (`BlurPluginEnum`) and by their
major version, which saved projects keep. The version decides the filters and parameters a render can use.

- **Blur**, **Laplacian**, **Sharpen**, **Soften**: version 5 adds the FIR Gaussian (the default filter);
  Sharpen and Soften 5 add Minimum and Maximum; Blur 5 adds Quality.
- **ErodeBlur**: version 5 has a per-axis Size, the FIR Gaussian, the remap thresholds of
  [section 7](#7-erodeblur), and its own Quality. Version 4 used a triangle filter and the thresholds of
  its blurred step edge.
- **ChromaBlur**, **Bloom**, **EdgeExtend**, **EdgeDetect**: the recursive and iterated-box filters only.
- **EdgeDetectWrapper** (version 1) is EdgeDetect 5 between the blur of Blur 5 and the erosion of ErodeBlur 5
  (see [section 6](#6-what-each-plug-in-does-with-the-blur)).

The parameters are read once per render into `CImgBlurParams`
([getValuesAtTime](CImgBlur.cpp#L2359-L2691)). The Quality is $-1$ for the plug-ins and versions that do not
have one, so a single test decides whether the Quality path is used:
[usesQuality](CImgBlur.cpp#L3332-L3338) is true for Blur 5 with a Quality of 0 or more, with the FIR Gaussian, Box,
Triangle or Quadratic filter, and no derivative.

## 2. Sizes and kernels

Every later stage needs to know which kernel a size gives. The size $s$ is in pixels at the render scale (the x
size is divided by the pixel aspect ratio), and each filter interprets it in its own way.

**The FIR Gaussian** ([makeFirKernel](CImgBlur.cpp#L473-L491),
[firGaussianRadius](CImgBlur.cpp#L453-L462)) has the half kernel

```math
w(i) = \frac{2^{-(2i/s)^2}}{\sum_{j=-R}^{R} 2^{-(2j/s)^2}}, \qquad 0 \le i \le R = \lfloor 1.5\,s \rfloor,
```

whose value halves at $i = s/2$: $s$ is the full width at half maximum. Below $R = 1$ the kernel is the identity.
[firGaussian](CImgBlur.cpp#L567-L642) convolves each line with it, after repeating the edge pixel or adding
black samples on each side, and computes the derivatives (orders 1 and 2) by centred finite differences. The
lines are processed in parallel by blocks of 256, and the render can be aborted between two blocks.

**The recursive filters** ([blurRecursiveGaussian](CImgBlur.cpp#L3557-L3583)) are CImg's Young-van
Vliet Gaussian (Young and van Vliet [[1]](#ref-1) (1995), Young, van Vliet and van Ginkel [[2]](#ref-2) (2002),
with the boundary conditions of Triggs and Sdika [[3]](#ref-3) (2006)) and Deriche quasi-Gaussian (Deriche
[[4]](#ref-4) (1990)), of standard deviation $\sigma = s/2.4$, close to the
$s/(2\sqrt{2\ln 2}) = s/2.355$ of a full width $s$. They have infinite support, so a white dot leaves very small
values far away. **The iterated boxes** ([blurIteratedBox](CImgBlur.cpp#L3587-L3615)) apply CImg's box
filter of width $s$ once (Box), twice (Triangle) or three times (Quadratic).

**The sampled kernels** of Blur 5 ([makeSampledKernel](CImgBlur.cpp#L1641-L1655)) sample continuous
filters at the pixels, so that any size, not only an odd whole number, gives the expected width. The size $s$ is
the width of the Box; the Triangle and the Quadratic are that Box convolved with itself once and twice, as the
iterated boxes are, so they span $2s$ and $3s$. For the Box, the weight of pixel $i$ is the part of $[i - \tfrac12, i + \tfrac12]$ inside $[-\tfrac s2, \tfrac s2]$,
divided by $s$ ([makeSampledBoxKernel](CImgBlur.cpp#L1599-L1610)). The last pixel is partly covered,
and the weights sum to 1 for any $s$. With $t = |i|/s$, the Triangle is $1 - t$, and the Quadratic is the quadratic
B-spline of knot spacing $s$:

```math
q(t) = \begin{cases} \tfrac34 - t^2 & t \le \tfrac12 \\ \tfrac12\left(\tfrac32 - t\right)^2 & \tfrac12 < t \le \tfrac32, \end{cases}
```

both normalized to sum 1 ([makeSampledSplineKernel](CImgBlur.cpp#L1616-L1637)). Their radii are
$\lceil (s-1)/2 \rceil$, $\lceil s \rceil - 1$ and $\lceil 1.5 s \rceil - 1$
([sampledKernelRadius](CImgBlur.cpp#L1581-L1594)). A size of at most 1 gives the identity for the Box and the
Triangle. The Quadratic reaches $1.5 s$, so it gives the identity only up to $s = \tfrac23$, and its kernel grows
continuously from there ([sampledFilterIsNoOp](CImgBlur.cpp#L1569-L1576)).

The figure below draws the four half kernels at $s = 3.5$, a size that iterated boxes cannot make. The sampled Box
ends with a partial pixel at $i = 2$, the Triangle and the Quadratic decrease smoothly, and the FIR Gaussian lies
between them, with a longer tail cropped at $i = 5$.

![The half kernels of size 3.5](doc/kernels.png)

[blur](CImgBlur.cpp#L3516-L3540) dispatches a full-resolution blur to the family of the filter. A blur too small to
change the image (a Gaussian of radius 0, or $`\sigma \lt 0.1`$ for the recursive ones) is skipped, and the render
then returns early, except for Bloom, EdgeExtend and Laplacian, whose result still combines the blur with the
source ([blurIsSkipped](CImgBlur.cpp#L3446-L3453), [gaussianIsNoOp](CImgBlur.cpp#L3457-L3472)).

## 3. The Quality reduction

With the kernels defined, the cost of a large blur is the next problem: its kernel grows with $s$. The Quality
path shrinks the problem first. It is shared by Blur 5 (with the FIR Gaussian and the sampled kernels) and ErodeBlur
5 (with the FIR Gaussian).

**The factor.** For a size $s$ and a Quality $Q$, [reducedBlurFactor](CImgBlur.cpp#L1551-L1562) returns

```math
f = \begin{cases} 1 & s \le Q' \\ \lceil s / Q' \rceil & \text{otherwise,} \end{cases} \qquad Q' = \max(Q, 1),
```

the smallest integer that makes the filter no larger than $Q'$ pixels on the reduced line ($s/f \le Q'$). Each
axis has its own factor. Quality 0 is the strongest reduction, the same as Quality 1. Blur 5 uses its sampled
kernels even at $f = 1$, never the old filters.

**The geometry** ([ReducedLine](CImgBlur.cpp#L1681-L1697), [makeReducedLine](CImgBlur.cpp#L1701-L1718))
fixes where a line meets the reduced image. The reduced pixel $k$ averages the pixels $kf$ to $kf + f - 1$. The
blocks are aligned on the multiples of $f$ in pixel coordinates, not on the render window, so two tiles of an
image, or two render windows, use the same blocks and give the same values. The pixel $X$ takes the reduced value
at the position of its centre,

```math
u(X) = \frac{X + \tfrac12}{f} - \tfrac12,
```

between the reduced pixels $\lfloor u \rfloor$ and $\lfloor u \rfloor + 1$. This is the position of the centre of
pixel $X$ on the reduced line, where the reduced pixel $k$ is centred at $k$, so the enlarged image is not
shifted, along either axis, for any factor.

**The three stages** then run on each line, in [reducedBlurAxis](CImgBlur.cpp#L1833-L1910):

```mermaid
flowchart LR
    A["line of n pixels<br/>(from the pixel origin)"] --> B["reduceLine<br/>mean of each block of f pixels"]
    B --> C["blurReducedLine<br/>kernel of size s/f"]
    C --> D["enlargeLine<br/>linear interpolation at u(X)"]
    D --> E["line of n pixels"]
```

[reduceLine](CImgBlur.cpp#L1722-L1740) computes the block means, over the reduced pixels that the blur will read.
[blurReducedLine](CImgBlur.cpp#L1744-L1758) convolves them with the kernel of size $s/f$
([makeReducedKernel](CImgBlur.cpp#L1660-L1672)): the FIR Gaussian or the sampled filter.
[enlargeLine](CImgBlur.cpp#L1766-L1781) interpolates the blurred reduced line linearly at $u(X)$, and takes a reduced pixel as it
is where $u(X)$ falls on it (a block centre of an odd $f$), so that an infinite neighbour of weight 0 makes no
NaN. The x pass
runs on every line of the image, then the y pass on every column
([reducedBlur](CImgBlur.cpp#L3487-L3511)). With the FIR Gaussian and $f = 1$, the full-resolution
[firGaussian](CImgBlur.cpp#L567-L642) does the work instead.

The figure below follows a step edge between pixels 21 and 22 through the three stages, for the FIR Gaussian of
size 12 with Quality 4 ($f = 3$). The block that straddles the edge averages to $2/3$. The blurred reduced pixels
(drawn at their block centres) fall on the full-resolution blur, and the enlarged line interpolates between
them. It stays within about 0.015 of the full-resolution result, the price of about a ninth of its multiply-adds
($1/f^2$ per pass: $f$ times fewer pixels, each with a kernel $f$ times shorter).

![A step edge through the reduction, the blur and the enlargement](doc/reduction.png)

## 4. Boundaries and the source region

The reduction reads blocks that may extend past the image, so the next question is what lies outside it. Two
conventions exist, chosen by the Border Conditions parameter (ErodeBlur 5 always uses the first). *Nearest*
repeats the nearest pixel of the source region of definition, before the reduction. *Black* reads 0 outside it.
In the Quality path, the source region is the region of definition of the source clip at the render scale, not
the image buffer, so the margin that the host adds around the render window does not change the result.
[reduceLine](CImgBlur.cpp#L1722-L1740) clamps the sample index to the samples of that region (Nearest), or
skips the samples outside it (Black). The full-resolution filters apply the same convention at the edges of
the buffer that they receive. EdgeDetectWrapper's erosion is the exception: its input is the edge matte, which can
extend past the source region of definition (Expand RoD), so it repeats the last pixels of its buffer instead, the
edge matte clipped to the output region of definition ([erodeBlurStage](CImgBlur.cpp#L3649-L3668)); inside the
source region of definition, the two give the same result.

## 5. Regions of interest and of definition

The boundary convention says what is read outside the image; the host also needs to know how far the blur reads
inside it. [getRoI](CImgBlur.cpp#L2859-L2904) pads the requested rectangle by the margin of each axis, and
[getRegionOfDefinition](CImgBlur.cpp#L2744-L2812) pads the source region by how far the blur
spreads it when Expand RoD is checked. Both use the largest blur
([largestBlurSizes](CImgBlur.cpp#L3401-L3412)): Bloom's last one, of size $s\rho^{n-1}$, where $\rho$ is
the Ratio and $n$ the Count.
The margins that the blur reads are:

- the (quasi-)Gaussians: $`\max(3, \lceil 1.5\,s \rceil)`$, plus $2f + 1$ pixels with a reduction
  ([gaussianMargin](CImgBlur.cpp#L3417-L3421), [reducedBlurMargin](CImgBlur.cpp#L3349-L3352)):
  the reduction and the enlargement each read up to one reduced pixel beyond the kernel;
- the sampled kernels: $`f\,(R_{s/f} + 2) + 1`$, with $R_{s/f}$ the radius of the kernel of size $s/f$
  ([sampledBlurMargin](CImgBlur.cpp#L3357-L3368));
- ErodeBlur 5: the Gaussian margin of its blur size ([erodeBlurMargin](CImgBlur.cpp#L3372-L3383));
- the iterated boxes: the box half-width times the number of boxes
  ([boxIterations](CImgBlur.cpp#L3438-L3441)).

The blur spreads a pixel less far than it reads, because the extra reduced pixels that the RoI covers only
complete the blocks at its edges. With the Quality (Blur 5 and ErodeBlur 5), the region of definition is
therefore the true reach of the blur ([reducedBlurReach](CImgBlur.cpp#L1802-L1824)), exact with the Black boundary; with Nearest, the reach of the source pixels, the repeated edges beyond it not being part of the output. For a source
$[x_1, x_2)$ along an axis, the nonzero reduced pixels are those whose block meets it, from
$k_1 = \lfloor x_1/f \rfloor - R$ to $k_2 = \lfloor (x_2 - 1)/f \rfloor + R$ after the blur, where $R$ is the
radius of the reduced kernel. A pixel $X$ is reached when its position $u(X)$ is within one reduced pixel of
them, which gives

```math
X_1 = f k_1 + \left\lfloor \frac{-f - 1}{2} \right\rfloor + 1, \qquad X_2 = f k_2 + \left\lfloor \frac{3f - 2}{2} \right\rfloor + 1,
```

the region being $[X_1, X_2)$. At $f = 1$, it is the source padded by $`R = \lfloor 1.5\,s \rfloor`$ for the
FIR Gaussian. At size 17 and Quality 15 ($f = 2$, $R = 12$), it is still 25 pixels on each side of a source
from 4 to 14, where the margin that the blur reads is 31. The other filters and versions pad the source by the
margin that the blur reads, as before.

The margins are clamped so that an absurd size cannot overflow an integer. Then, on Natron, Crop To Format
([cropRoDToFormat](CImgBlur.cpp#L2818-L2854)) clamps the expanded region to the project format, on the sides
where the source was inside the format. A source that already extended past the format is never cropped.

## 6. What each plug-in does with the blur

The regions fixed, [render](CImgBlur.cpp#L2906-L3050) runs the blur and combines it with the source. Each plug-in
reuses the blur of the previous sections in its own way:

- **Blur** returns the blurred image. With derivatives, computed at a render scale $a$, the result is multiplied
  by $a$ per order and axis ([derivativeScale](CImgBlur.cpp#L3209-L3231)), because
  $\frac{d}{dx} f(ax) = a f'(ax)$.
- **Laplacian** returns the source minus its blur (not the sum of second derivatives).
- **Sharpen** and **Soften** add to the source ±Amount times the difference $d$ between the source and its
  blur. From version 5, the magnitude of $d$ is first reduced by Minimum and clamped to Maximum
  ([sharpenSoftenDelta](CImgBlur.cpp#L646-L654)).
- **ChromaBlur** converts the image to the CIE xyY colour space, blurs the chromaticity $(x, y)$ only, and
  converts back ([rgbToLuminanceChromaticity](CImgBlur.cpp#L3240-L3258),
  [luminanceChromaticityToRgb](CImgBlur.cpp#L3286-L3301)).
- **Bloom** averages $n$ (the Count) blurs of sizes $s, s\rho, \dots, s\rho^{n-1}$ ($\rho$ the Ratio) of the
  source.
- **EdgeExtend** blurs the image (premultiplied first if Premult Source is checked) $n$ times ($n$ the Slices) with sizes $s_1, 2 s_1, \dots, n s_1$, where
  $s_1 = s/\sqrt{n(n+1)(n+\tfrac12)/3}$ gives a total variance equal to that of one blur of size $s$, and merges
  each blur under the previous result.
- **EdgeDetect** has its own render (gradient filters, then an optional erosion and non-maximum suppression).
- **EdgeDetectWrapper** runs three stages of the other plug-ins, in this order
  ([edgeDetectStages](CImgBlur.cpp#L3750-L3771)). The blur of Blur 5 comes first
  ([blurStage](CImgBlur.cpp#L3621-L3641), with the FIR Gaussian, Blur Quality and the nearest pixel repeated outside
  the image: [preBlurParams](CImgBlur.cpp#L2703-L2714)). Then come the edges of EdgeDetect 5, with its threshold.
  Last, the erosion or dilation of ErodeBlur 5, with Blur 0 and Quality 15 ([erodeBlurStage](CImgBlur.cpp#L3649-L3668)),
  clamps the edges to $[0, 1]$ (Erode Size 0 leaves them unchanged). So the threshold comes before the erosion. With the detectors that have a
  derivative filter (quasi-Gaussian to Quadratic), Blur Size is the size of that filter, as in EdgeDetect.
- **ErodeBlur** remaps the blurred mask, as the next section describes.

## 7. ErodeBlur

ErodeBlur is the plug-in that most changes the meaning of the blur, so it gets a section of its own. It runs in
three stages: the geometry turns the two signed sizes into radii, the thresholds turn the radius into $t_0$ and
$t_1$, and the remap turns the blurred mask into the eroded one.

**The geometry** ([erodeBlurGeometry](CImgBlur.cpp#L1510-L1544)). The sizes $(S_x, S_y)$, in pixels
($S_x$ divided by the pixel aspect ratio), are positive to erode and negative to dilate. A single blur and remap
cannot erode along one axis and dilate along the other, so when the signs differ only the larger size is applied
(x if they are equal), and the other is taken as 0. An axis of size 0 is not blurred. Each blurred axis of radius
$r = |S|$ gets the FIR Gaussian of size

```math
s(r) = r + \max(r, 1)
```

([erodeBlurSize](CImgBlur.cpp#L1501-L1505)), twice the radius from 1 pixel on. Below 1 pixel the size stays
above 1, so that a partial erosion still blurs the edge pixels. The thresholds use one radius, the geometric mean
$r = \sqrt{r_x r_y}$ when both axes are blurred, or the radius of the only blurred axis
([ErodeBlurGeometry::radius](CImgBlur.cpp#L1492-L1495)). So the result changes abruptly as one size reaches 0:
$(0.01, 4)$ uses $r = 0.2$, but $(0, 4)$ uses $r = 4$.

**The thresholds** ([dilationThresholds](CImgBlur.cpp#L1933-L1946),
[erodeBlurThresholds](CImgBlur.cpp#L1953-L1965)). For a dilation of radius $r$ and Blur $b$, the low
threshold is

```math
t_0 = \max\!\left(0,\; c - \frac{k_\text{low}}{r}\right),
```

and the high one, at Blur 0, is

```math
h_0(r) = \begin{cases} c + \dfrac{k_\text{high}}{r} & r > 1 \\[1ex] \dfrac{1 + r - r^2}{1 + 3r} - d\,r^2 & r \le 1, \end{cases} \qquad d = \tfrac14 - c - k_\text{high},
```

with $c = 0.119263$, $k_\text{low} = 0.109473$ and $k_\text{high} = 0.124277$. Blur moves it linearly,

```math
t_1 = \min\!\big(1,\; h_0(r) + b\,\delta(r)\big), \qquad \delta(r) = \begin{cases} \tfrac12 - h_0(r) & r > 1 \\[0.5ex] \dfrac{r^2}{1 + 3r} + d\,r^2 & r \le 1, \end{cases}
```

so that Blur 1 maps the original edge (the blurred value 0.5) to 1 from a radius of 1 pixel on. The term $`d\,r^2`$
makes both $h_0$ and $\delta$ continuous at $r = 1$, where they equal $c + k_\text{high} = 0.2435$ and $0.2565$.
The output therefore does not jump as the size crosses one pixel. An erosion is the dilation of the complement:
its thresholds are $1 - t_1$ and $1 - t_0$. A negative Blur may bring $t_1$ below $t_0$; the remap is then a
step at $t_0$.

The figure below draws $t_0$, and $t_1$ at Blur 0 and 1, against $r$. The high threshold falls from 1 (no
dilation) to 0.2435 at $r = 1$, then slowly towards $c$; at Blur 1 it stays at 0.5 above $r = 1$; the low one is 0
up to $r = k_\text{low}/c = 0.92$. Both laws meet at $r = 1$ without a step, with only a change of slope.

![The dilation thresholds against the radius](doc/thresholds.png)

**The remap** ([erodeBlurRemap](CImgBlur.cpp#L1971-L1986)) maps each blurred value $v$ to
$(v - t_0)/(t_1 - t_0)$, clamped to $[0, 1]$. Version 4 keeps a value equal to both thresholds when they are equal
(instead of 0/0). Version 4's thresholds ([erodeThresholdsV4](CImgBlur.cpp#L3199-L3205)) are the values,
at $S - \tfrac12$ and $S + \tfrac12$, of a step edge blurred by the triangle filter of width $2|S|$
([blurredStep](CImgBlur.cpp#L1995-L2009)).

## 8. Edge cases

The stages above assume ordinary sizes; a few inputs take other paths.

- A size of 0 (on both axes for ErodeBlur) leaves the image unchanged: the render returns before the blur, and the
  plug-in reports an identity ([isIdentity](CImgBlur.cpp#L3065-L3128)). Any other ErodeBlur size blurs: as $r$
  goes to 0, the blur of width 1 still moves the edge pixels by about 0.056.
- NaN sizes count as 0. Sizes are clamped, so that the kernel radii and margins stay within an `int`, and the
  factor stays at most `INT_MAX / 4`.
- With a derivative, Blur 5 does not reduce: the FIR Gaussian runs at full resolution, and Box, Triangle and
  Quadratic use the iterated boxes, as before version 5, because the sampled kernels do not differentiate.
- A render can be aborted between two blocks of 256 lines in the FIR Gaussian and the reduced blur, and between
  the two axes in the recursive filters and the iterated boxes. The image is then partly filtered, and the render
  returns without combining it.
- A memory allocation failure in the line buffers is reported to the host as an out-of-memory error, never thrown
  from a parallel region.

## 9. Cost

The edge cases aside, what matters in practice is how the cost grows with the size, which is what the Quality
reduction of [section 3](#3-the-quality-reduction) bounds. Each pass costs, per pixel, one read and write for the reduction and the enlargement, plus $(2R + 1)/f$
multiply-adds for the blur of the reduced line, with $`R \approx 1.5\,s/f`$ for the FIR Gaussian. With
$f = \lceil s/Q \rceil$, the kernel has at most about $3Q$ taps, so the cost per pixel is bounded by Quality,
whatever the size: a Quality of 15 keeps a size-300 blur ($f = 20$) at 45 taps per reduced pixel, about 2 per
pixel. Without a reduction the FIR Gaussian costs $3s$ multiply-adds per pixel and pass. The recursive filters
cost a constant per pixel, but have no finite support. The lines run in parallel with OpenMP, each thread with its
own buffers, allocated before the parallel region.

## 10. Porting to the GPU

The cost of [section 9](#9-cost) is bounded per pixel, but every pixel is still read and written several times
per axis, on the CPU threads alone. This section asks whether the family would run better on a GPU, stage by
stage, and what a port through the OFX GPU render suites would take. In short: the current versions (the FIR
Gaussian, the sampled filters and the Quality reduction) are a good fit, since every stage is a gather with a
short kernel; the recursive filters and the iterated boxes of the older versions are a poor one, and are best
kept on the CPU at first.

**The Quality path.** The three stages of [section 3](#3-the-quality-reduction) are separable and run on
independent lines. On a GPU, each line (or a group of lines) is a work group. [reduceLine](CImgBlur.cpp#L1722-L1740)
gives one thread per reduced pixel, which averages its $f$ pixels; [blurReducedLine](CImgBlur.cpp#L1744-L1758)
convolves the reduced line with at most $2\lfloor 1.5Q \rfloor + 1$ taps (45 at the default Quality), so the reduced line fits
in shared (threadgroup, local) memory; and [enlargeLine](CImgBlur.cpp#L1766-L1781) gives one thread per output
pixel, which reads two reduced values. The three stages of one axis fuse into one kernel per line, which reads
the line once and writes it once, so a blur costs two full-image passes (x, then y) and one intermediate image,
the size of the render window plus the margins of [section 5](#5-regions-of-interest-and-of-definition). The
y pass reads columns: with a row-major image, a work group should cover a tile of several columns, so that its
reads stay contiguous, or the x pass should write its result transposed. The block alignment of section 3 is in
image coordinates, so the GPU tiles give the same values as the CPU ones.

The interpolation must be the plug-in's own, not the texture unit's: hardware bilinear filtering computes its
weights with a few bits of fraction (8 on most GPUs), which would change the result by up to about $1/512$ of a
step. The weights are better computed from integers. With $X = kf + j$ and $`0 \le j \lt f`$, the position
$u(X) = (X + \tfrac12)/f - \tfrac12$ is $k + (2j + 1 - f)/(2f)$, so the fraction is exact for any image size,
where a float $u$ loses its fraction bits on wide images.

**The full-resolution FIR Gaussian** ([firGaussian](CImgBlur.cpp#L567-L642), $f = 1$, or with a
derivative) is the same gather, with $2R + 1 \approx 3s$ taps: a shared-memory tile of the line plus $R$ pixels on
each side, one thread per output pixel. Its cost grows with $s$, as on the CPU. **ErodeBlur's remap**
([erodeBlurRemap](CImgBlur.cpp#L1971-L1986)) and the per-pixel combinations of
[section 6](#6-what-each-plug-in-does-with-the-blur) (Laplacian, Sharpen and Soften, ChromaBlur's conversions)
are one thread per pixel, and fuse into the last blur pass. The thresholds and the kernels depend only on the
parameters: they are computed once per render on the CPU, in double, and passed to the GPU as constants. Bloom
and EdgeExtend run several blurs of growing sizes, one after the other: one fused pass pair per blur.

**The recursive filters** ([blurRecursiveGaussian](CImgBlur.cpp#L3557-L3583), from CImg) are causal and
anticausal recurrences along each line, so each line is sequential: one thread per line leaves a few thousand
threads for a 4K image, too few to fill a GPU, and the x pass reads with a stride. Parallel formulations of linear
recurrences exist, which split each line into blocks and propagate the block boundaries, as Nehab, Maximo, Lima
and Hoppe [[5]](#ref-5) (2011) describe for GPUs, but they are a project of their own, with the boundary conditions
of Triggs and Sdika [[3]](#ref-3) on top. **The iterated boxes** ([blurIteratedBox](CImgBlur.cpp#L3587-L3615))
are running sums: on a GPU, a parallel prefix sum per line, whose float round-off grows with the line length.
Both serve the older versions and the derivatives; a port can leave them on the CPU.

**Precision.** The CPU code keeps its line buffers, kernels, block means and interpolation in double. Metal has no
double, and double is slow on consumer CUDA and OpenCL devices, so a port computes in float. That is enough for the
Quality path: each output sums at most a few dozen terms of a kernel that sums to 1, so the round-off stays near
$10^{-7}$ relative, well under the $10^{-5}$ to $10^{-4}$ tolerances of the tests. The full-resolution FIR Gaussian
sums about $3s$ terms, whose float round-off grows only as the square root of their number, which stays within those
tolerances at the sizes that run without a reduction; the prefix sums of the iterated boxes would not, without a
compensated or blocked sum. The fused multiply-adds of a GPU compiler change the last bits only. NaN must behave as
on the CPU, which relies on IEEE arithmetic (it is built without fast-math): no fast-math option (CUDA's
`--use_fast_math`, OpenCL's `-cl-fast-relaxed-math` and `-cl-finite-math-only`, Metal's fast-math mode, which is the
default of `MTLCompileOptions` and must be switched off). GLSL gives no guarantee on NaN, so an OpenGL port needs a
test of its NaN cases on each driver. No stage needs atomics, so the results are deterministic.

**The APIs.** Every stage of the Quality path is a gather with a fixed output pixel, so it maps to OpenGL fragment
shaders: each stage is a pass that draws into a float framebuffer, with texel fetches (no filtering) from the
previous one, six passes for a blur instead of two fused kernels, and the reduced line held in a texture instead of
shared memory. That works with OpenGL 3.2 to 4.1, which is all that macOS offers; compute shaders, which would allow
the fused kernels and the shared memory, need OpenGL 4.3, which macOS does not have. The recursive filters cannot
be written as fragment shaders at all. In CUDA, Metal and OpenCL the same fused kernels apply, and they differ only
by their kernel language (CUDA C++, the Metal Shading Language, OpenCL C) and their memory qualifiers. The kernels
are short, so one shared source, with a few macros for the qualifiers, the thread indices and the barriers, is
realistic for those three; GLSL needs its own passes. No FFT is involved.

The first target should be the OpenGL render suite, for the Quality path of Blur 5 and ErodeBlur 5: openfx-misc
already builds with `OFX_SUPPORTS_OPENGLRENDER`, hostDemo renders with OpenGL in rendertest's GPU mode, and Natron
renders OFX plug-ins with OpenGL, as well as with CUDA, Metal and OpenCL buffers in its 2.6 branch. The fused
kernels in OpenCL then cover the other hosts and the other vendors; CUDA and Metal, from the same source, follow
where a host prefers them.

**OFX integration.** OpenGL rendering has been in OFX since 1.3: the plug-in sets
`kOfxImageEffectPropOpenGLRenderSupported` to "true" (not "needed", so that the CPU render stays), the host sets
`kOfxImageEffectPropOpenGLEnabled` in the render action and passes textures through `kOfxOpenGLRenderSuite`, and
the plug-in builds its shaders in `kOfxActionOpenGLContextAttached` and frees them in
`kOfxActionOpenGLContextDetached`. The buffer APIs came with OFX 1.5: `kOfxImageEffectPropCudaRenderSupported`
(and `kOfxImageEffectPropCudaStreamSupported`), `kOfxImageEffectPropMetalRenderSupported` and
`kOfxImageEffectPropOpenCLRenderSupported`. In a render action the host then sets
`kOfxImageEffectPropCudaEnabled`, `kOfxImageEffectPropMetalEnabled` or `kOfxImageEffectPropOpenCLEnabled`, and
passes the queue to use, `kOfxImageEffectPropCudaStream`, `kOfxImageEffectPropMetalCommandQueue` or
`kOfxImageEffectPropOpenCLCommandQueue`. When a render has one of them set, its images are on the GPU, so the GPU
path must handle every parameter value of that render. Since OFX 1.4 a plug-in may switch
`kOfxImageEffectPropOpenGLRenderSupported` on an instance ("the plug-in can during instance change switch from true
to false and false to true"), and the current OFX headers allow the same for the buffer APIs ("An instance inherits
the value set on the plug-in descriptor until the plug-in sets this property on the instance"); OFX 1.5.1 sets them
on the descriptor only. So an instance whose filter or derivatives have no GPU path turns its GPU support off, on
hosts that allow it; on the others, those paths must exist on the GPU too, or the plug-in advertises no buffer API.
The CPU render stays the default: OFX 1.4 hosts, and hosts without a GPU, never set the GPU properties.
CImgBlur has no OpenGL render today, so the port adds one; it reuses nothing but the kernels, the factor and the
thresholds, which the CPU code already computes.

**Effort and order.** The OpenGL fragment-shader port of the Quality path, with the per-pixel combinations of Blur
5 and ErodeBlur 5 and the instance switch for the other filters, is a medium task: the shaders are short, but the
regions, the tiles, the render scale and the NaN cases need the same tests as the CPU path (rendertest's GPU mode
runs them). The fused kernels for OpenCL, then CUDA and Metal, are another medium task. The full-resolution FIR
Gaussian comes with them almost for free. The recursive filters and the iterated boxes, for the older versions
and the derivatives, are a large task with little benefit, and come last, if at all.

## 11. Known differences from the reference host

The stages above, cost included, describe what the plug-in computes; the compatibility tests compare that with
the reference host. These differences are measured by those tests, and the output is kept as it is: the plug-in
follows the reference host's features, not the details of its computation.

- **The reduction factor.** The factor here is $\lceil s/Q \rceil$, the one the Quality hint describes. The
  reference host uses other factors near some multiples of the Quality (for example 1 instead of 2 for a Box of
  size 5 at Quality 4, 4 instead of 3 for a Triangle or Quadratic of size 12 at Quality 4, 3 instead of 4 for a
  Box of size 7 at Quality 2). Those cases differ by up to about 0.06.
- **Quality 0.** Here Quality 0 is the strongest reduction, the same as Quality 1. At Quality 0, a large
  blur differs from the reference host's everywhere: by up to 0.78 for an FIR Gaussian of
  size 12 on values from -1 to 3.
- **Expand RoD with a reduction.** Here the region of definition is the true reach of the reduced blur
  (section 5). The reference host's is one pixel larger on each side when the blur is reduced; without a
  reduction, both pad the source by $`\lfloor 1.5\,s \rfloor`$.
- **The enlargement positions.** Here every pixel takes the reduced value at the centre of its block along both
  axes. With an even factor, the reference host samples half a pixel earlier along x, and treats the end of the
  lines specially. The results then differ by up to about 0.06 on blurs, and up to about 0.4 on the edge column
  of an ErodeBlur mask.
- **ErodeBlur's axes.** When one axis has a size of 0, or is dropped because the signs differ, the reference host
  behaves as if that axis had a size of $\min(0.2, r)$ pixels, $r$ being the radius of the other axis: it blurs
  both axes, and its thresholds use $\sqrt{r \min(0.2, r)}$. Here, that axis is not blurred, and the thresholds
  use $r$. Masks with a zero axis or opposite signs differ near their edges, by up to about 0.6. A small non-zero
  axis is applied as given here.
- **ErodeBlur's thresholds near one pixel.** The reference host's high threshold jumps at $r = 1$ (from 0.25 to
  0.2435). The continuity term here removes the jump, which changes the output by up to about 0.02 next to the
  edge for radii up to 1 pixel, the default size included.
- **An odd factor on an ErodeBlur mask.** With a size of 9 and Quality 4 (factor 5), two columns at an edge differ
  by up to 0.37: the edge lands about 0.6 pixel from the reference host's.

## References

<a id="ref-1"></a>[1] I. T. Young, L. J. van Vliet, "Recursive implementation of the Gaussian filter", Signal
Processing 44(2), 139-151, 1995. https://doi.org/10.1016/0165-1684(95)00020-E

<a id="ref-2"></a>[2] I. T. Young, L. J. van Vliet, M. van Ginkel, "Recursive Gabor filtering", IEEE Transactions
on Signal Processing 50(11), 2798-2805, 2002. https://doi.org/10.1109/TSP.2002.804095

<a id="ref-3"></a>[3] B. Triggs, M. Sdika, "Boundary conditions for Young-van Vliet recursive filtering", IEEE
Transactions on Signal Processing 54(6), 2365-2367, 2006. https://doi.org/10.1109/TSP.2006.871980

<a id="ref-4"></a>[4] R. Deriche, "Fast algorithms for low-level vision", IEEE Transactions on Pattern Analysis and
Machine Intelligence 12(1), 78-87, 1990. https://doi.org/10.1109/34.41386

<a id="ref-5"></a>[5] D. Nehab, A. Maximo, R. S. Lima, H. Hoppe, "GPU-efficient recursive filtering and summed-area
tables", ACM Transactions on Graphics 30(6), 176, 2011. https://doi.org/10.1145/2070781.2024210
