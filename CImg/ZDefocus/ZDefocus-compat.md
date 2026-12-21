# ZDefocusCImg: the compatibility build

## TL;DR

ZDefocusCImg follows the parameters and the renders of the same-named node of the reference host
([ZDefocus.md](ZDefocus.md), section 15). In two places its default build computes a kernel by a
method of its own, which we consider the more principled one: the edge of the Disc filter and the
kernel of Blur Inside. A build with the preprocessor macro `ZDEFOCUS_NK_COMPAT` defined uses the
reference's kernels there instead, as its renders show. This document describes the two
differences, what each build does, and why the default build keeps its own.

## Summary

The Disc filter of the default build weighs each kernel pixel by the exact fraction of its area
that lies inside the ellipse of the disc, whose edge is half a pixel inside the blur radius. The
reference's renders of an impulse fit a different edge instead: a step about 0.57 pixel inside the
blur radius, smoothed by a Gaussian of standard deviation 0.23 pixel and sampled at the pixel
centres. The two edges differ by a few thousandths on an impulse, and the difference grows as the
kernel shrinks. Blur Inside, the slight blur of the pixels that the defocus leaves sharp, is the
separable binomial kernel $[1/8, 3/4, 1/8]$ in the default build; the reference's renders give
$[a, 1 - 2a, a]$ with $a = 0.126653$. The compatibility build uses the reference's edge and weight,
and the parity tests then pass where the default build has documented expected failures. Every
other difference from the reference (ZDefocus.md, section 15) is the same in both builds.

## Introduction

A plug-in that follows another node has to decide, for each behaviour of that node's renders,
whether it is a feature that users rely on, a defect, or a choice between methods that are both
reasonable. ZDefocusCImg copies the features and fixes the defects in every build. The two
behaviours here are of the third kind: neither kernel is wrong, but the default build's are exact
results of a simple definition (the area coverage of an ellipse, the binomial approximation of a
Gaussian of half a pixel), while the reference's are fits whose definition is not documented. The
compatibility build exists for the parity tests and for users who need the reference's numbers.

Every statement below about the reference is a statement about its renders: "the reference does
$X$" means that a model with that rule reproduces them within the stated residual, not that its
code is known to compute it that way. The parity tests
([tests/nuke/cases/ZDefocusCImg.py](../../tests/nuke/cases/ZDefocusCImg.py)) render the reference
node and ZDefocusCImg on the same inputs and compare the pixels with a tolerance that allows for
rounding.

Section 1 says how the compatibility build is made and tested. Section 2 describes the two
behaviours that only it reproduces: the Disc's edge (2.1) and the Blur Inside kernel (2.2).
Section 3 says what stays different in both builds.

## 1. The compatibility build

`ZDEFOCUS_NK_COMPAT` is not defined by default, and no build option or parameter defines it: it is
set by hand on the compiler's command line; with CMake, append `-DZDEFOCUS_NK_COMPAT` to
`CMAKE_CXX_FLAGS`. It must be set for the whole CImg bundle, as `CMAKE_CXX_FLAGS` does, and not
for one source file: the inline functions of CImgAperture.h are compiled into both
CImgZDefocus.cpp and CImgDefocus.cpp, and a macro set in only one of them would give these
functions two different definitions in one bundle, which C++'s one-definition rule forbids.

The parameters, their labels and their hints are the same in both builds, and describe the
default build. Each behaviour sits in an `#ifdef ZDEFOCUS_NK_COMPAT` block next to the default
code, with a comment that names its section here: the Disc's edge in
[CImgAperture.h](../CImgAperture.h) ([`kDiscEdgeInset`, `discEdgeWeight()` and the kernel's
reach](../CImgAperture.h#L235-L321), [`discWeight()`](../CImgAperture.h#L381-L395),
[`discBlur()`](../CImgAperture.h#L651-L677)), in the paddings of
[CImgZDefocus.cpp](CImgZDefocus.cpp) ([`blurAndMergeSlice()`](CImgZDefocus.cpp#L936-L987) and
[`zdefocusPadding()`](CImgZDefocus.cpp#L1264-L1285)) and in its Filter Shape output
([`renderFilterShape()`](CImgZDefocus.cpp#L1352-L1447)), the Blur Inside kernel in
[`kInsideSide`](CImgZDefocus.cpp#L599-L610). The Disc aperture of
CImgAperture.h is ZDefocusCImg's only: DefocusCImg's Disc is the span disc, which the macro does
not change. A project renders the same in both builds wherever neither the Disc nor Blur Inside
is used.

The parity tests have a mode for the compatibility build, set by the environment variable
`ZDEFOCUS_NK_COMPAT`, with `PREFIX` an install of that build:

```sh
ZDEFOCUS_NK_COMPAT=1 pytest tests/nuke --ofx-prefix PREFIX -k ZDefocus
```

In that mode, the twenty cases that the default build fails only because of the Disc's edge or of
the Blur Inside kernel pass at their tolerances: the disc on an impulse and on a ramp at
several Sizes and Maximum Sizes, the Aspect Ratios, the Layer Curve, Gamma Correction, Depth of
Field, Mix, the Mask, the channels, the Bloom at Maximum Size 20, and Blur Inside on an in-focus
impulse. The other known differences stay, within the same bounds; the case of Blur Inside on the
unblurred pixels of level 0, which the reference leaves sharp, differs there by 0.442 at the
centre of the impulse instead of 0.4375. The probes of the parameters beyond their sliders
([tests/nuke/test_param_ranges.py](../../tests/nuke/test_param_ranges.py)) that differed only by the
Disc's edge match too, except at an Aspect Ratio of 2, 3 and 17, on the disc of radius 9.15 of the
probe case: there, 115, 85 and 27 of the 1024 pixels still differ, by up to 0.0050, 0.0068 and
0.028. The probe at 0.5 matches, but above an Aspect Ratio of 1 the disc of this build still differs
a little from the reference's on the cases' non-square pixels: the parity case at an Aspect Ratio of
2 passes here only at its own tolerance of $2\cdot10^{-3}$, twice the usual one (in the default
build it is a known difference). At 17, where the disc is about one pixel tall, the difference is
the same whether or not the padding covers the soft edge's whole reach (section 2.1).

## 2. The behaviours of the compatibility build

### 2.1 The Disc's edge

Let $r_x, r_y$ be the blur radii of a kernel level in pixels (they differ on non-square pixels or
with an Aspect Ratio), $r = \max(r_x, r_y)$, and $f = (r - \delta)/r$ the factor that brings the
edge $\delta$ pixel inside the radius along the larger axis, so that the edge is the ellipse of
radii $e_x = f r_x$, $e_y = f r_y$. Both builds normalize the kernel so that its weights sum to 1.

The default build has $\delta = 1/2$, and the weight of the kernel pixel $(d_x, d_y)$ is the area
of the part of the pixel's square $[d_x - 1/2, d_x + 1/2] \times [d_y - 1/2, d_y + 1/2]$ that is
inside the ellipse, computed exactly. Along the larger axis, the pixels that the disc covers, even
partly, are those whose centres are within the blur radius.

The compatibility build has $\delta = 0.57$, and the weight of a pixel depends only on the
distance of its centre to the centre of the kernel, in the metric where the ellipse is the circle
of radius $e_y$:

```math
d = \sqrt{\left(d_x\,\frac{e_y}{e_x}\right)^2 + d_y^2}, \qquad
w(d_x, d_y) = \frac{1}{2}\,\operatorname{erfc}\!\left(\frac{d - e_y}{0.23\sqrt{2}}\right),
```

set to 0 where $d - e_y > 1.1$ and to 1 where $e_y - d > 1.1$. The constants 0.57 and 0.23 are
fitted; the truncation at 1.1 is ours, where the Gaussian's tail is $8.7\cdot10^{-7}$. The kernel
spans the pixels within 1.1 of the edge in that metric. Along $y$, that is $e_y + 1.1$, at most 1.1
pixel beyond the blur radius (0.53 when $y$ is the larger axis). Along $x$, it is $e_x/e_y$ times as
far, $e_x (e_y + 1.1)/e_y$, which on a disc wider than tall (a large Aspect Ratio) lies well beyond
the blur radius: at a blur radius of 10 and an Aspect Ratio of 17, the kernel reaches 28 pixels from
its centre, 18 beyond the blur radius. This build pads the render window, the region of interest,
each slice and the Filter Shape output by that reach ([`discReach()` and
`discPadding()`](../CImgAperture.h#L280-L317)), so that no part of the kernel is cut off and the
result does not depend on how the host tiles the render.

This edge was fitted to the reference's renders of an impulse and of a ramp at Sizes 20, 10 and 8
at Maximum Size 40, and of an impulse at Maximum Size 10, with the kernel radii of ZDefocusCImg's
levels. The parity cases built on these renders pass at their tolerance, the disc cases within
$9\cdot10^{-4}$. On an impulse blurred by a single kernel level, the residual grows as the kernel
shrinks: $1.4\cdot10^{-4}$ at a kernel radius of 9.9, $8.9\cdot10^{-4}$ at 3.9 and
$2.3\cdot10^{-3}$ at 2.9.

The default build's edge differs from the reference's by up to $5.9\cdot10^{-4}$ on an impulse at
a kernel radius of 9.9, and by up to $3.0\cdot10^{-3}$ at about 3.5. It is kept as the default
because it is the exact antialiasing of a disc of a known radius: the kernel of a radius is
defined without a fitted parameter, and its weights stay within the blur radius plus half a pixel.
The reference's edge depends on two fitted constants, whose meaning is not documented.

### 2.2 The Blur Inside kernel

Blur Inside softens the pixels that the defocus does not blur, with a separable $3 \times 3$
kernel $[a, 1 - 2a, a]$ along each axis. The default build has $a = 1/8$: the binomial kernel
$[1/8, 3/4, 1/8]$, of variance $1/4$, the exact discrete kernel of a standard deviation of half a
pixel. The reference's renders of an in-focus impulse give $a = 0.126653$, a variance of 0.253306
(the centre weighs 0.557553, its neighbours 0.094571 and 0.016041), within $10^{-5}$; the
compatibility build uses that weight. At the centre of an impulse the two differ by
$4.95\cdot10^{-3}$.

Both builds compute the proxy renders (a reduced render scale) with the Gaussian of the same
variance, $\sqrt{2a}$ times the render scale. The pixels that get the kernel are the same in both
builds: every pixel that the defocus does not blur, where the reference softens only those whose
blur is exactly 0 and leaves the rest of the unblurred level sharp (section 3). Both builds blur
them among themselves, so that the edge of the unblurred region keeps its values ([Blur
Inside](ZDefocus.md#86-blur-inside-and-the-unblurred-pixels) in ZDefocus.md), and neither reproduces
the reference's renders at that edge, a known difference. On a dark in-focus edge at 0.07 in front
of a background at 4.0 blurred by 10 pixels, the reference renders the edge pixel 0.5677, with Blur
Inside on or off: $0.07 + a\,(4.0 - 0.07)$, with the side weight $a$ of its kernel, as if that pixel
took in its unblurred neighbour on the background side. With Blur Inside on, it also renders the
background pixel next to the edge 3.2485, for which its renders give no rule. Both builds keep 0.07
and 4.0.

## 3. Differences that both builds keep

The other differences from the reference, listed in [ZDefocus.md](ZDefocus.md), section 15, are
defects of the reference or features of ours, and no build reproduces them: the maths that put the
far pixels in front of the focus, the sharp band of the unblurred pixels that Blur Inside leaves
out, the values that the reference renders at the edge of the unblurred pixels (section 2.2), the
Bloom of the unblurred pixels and its Rec. 601 threshold, Fill Foreground off, the Layer Setup's
steps, the Bladed and Image filters' sizes and offsets, the Focal Point, and the values
beyond the sliders. The parity tests keep their documented expected failures in both modes.
