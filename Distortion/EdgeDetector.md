# The edge detector of LensDistortion's analysis

## TL;DR

[`detect`](EdgeDetector.cpp#L452-L470) finds the contours of an image as curves of points placed to a few hundredths
of a pixel. It smooths the image, keeps the pixels where the gradient is strongest across the contour, refines their
position with a parabola, links each point to its nearest neighbor on each side, and keeps the curves that are strong
enough. This is the method of Canny and Devernay. The code was written from an independent specification, without the
published program.

## Summary

The analysis of LensDistortion needs points on things that are straight in the scene. The better they are placed, the
better the lens is known, and clicks are only good to about a pixel. An edge detector places them by itself, or moves
the user's points to the nearest edge.

An edge point is a pixel whose gradient is longer than those of its two neighbors along the image axis that is closest
to the gradient. The top of the parabola through the three lengths gives its position between the pixels. Points are
then linked into curves, the shortest links first, each point having at most one link on each side. Two thresholds
decide what stays: a curve is cut where it is weaker than the low one, and a part is dropped if it never reaches the
high one.

On an edge blurred by one pixel, the largest error is about 0.03 pixel. Turning, mirroring or negating a smoothed
image gives the same curves. A frame of 1920 by 1080 takes about 20 ms on an Apple silicon Mac, on one thread.

## Introduction

The code is in [`EdgeDetector.h`](EdgeDetector.h) and [`EdgeDetector.cpp`](EdgeDetector.cpp), and knows nothing of
OFX. Sections 1 to 5 follow the image through the detector: smoothing, gradient, edge points, links and thresholds.
Section 6 moves a point to the nearest edge. Section 7 gives the measured accuracy, section 8 the special cases and
section 9 the cost. Section 10 tells where the method comes from, and what differs from the published one.

```mermaid
flowchart LR
    image["image"] --> smooth["smoothing"] --> gradient["gradient"] --> points["edge points"]
    points --> links["links"] --> thresholds["thresholds"] --> curves["curves"]
```

Pixel $(i, j)$ covers the square from $(i, j)$ to $(i+1, j+1)$, so its center is at $(i + \tfrac12, j + \tfrac12)$, as
in OFX.

## 1. Smoothing

The image is convolved with a Gaussian of standard deviation $\sigma$ (`sigma`), in a pass along the rows and one
along the columns ([`smoothedImage`](EdgeDetector.cpp#L216-L239)). The weights are $e^{-i^2 / 2\sigma^2}$ for
$\lvert i \rvert \le \lceil 3.72\,\sigma \rceil$, divided by their sum. Beyond its borders, the image is mirrored.

Smoothing removes noise, but it also moves things. A contour of radius $R$ moves towards its center by about
$\sigma^2 / 2R$, which doesn't matter for nearly straight lines, and two edges closer than a few $\sigma$ push each
other apart: the two sides of a line one pixel wide are found 1.26 pixels from its axis for $\sigma = 1$, instead of
0.5. A $\sigma$ of 1 suits most images.

## 2. The gradient

With $u$ the smoothed image, the gradient is

```math
g = \bigl( u(x+1, y) - u(x-1, y),\; u(x, y+1) - u(x, y-1) \bigr),
```

and its length $m = \lVert g \rVert$ is called the strength ([`strengthsOf`](EdgeDetector.cpp#L252-L265)). The
differences are not halved, so a sharp step of height $h$ has a strength of $h$ without smoothing. Smoothing lowers
it, to $0.64\,h$ for $\sigma = 1$ and $0.38\,h$ for $\sigma = 2$. The thresholds are compared with $m$.

## 3. The edge points

A pixel has an edge point if $m$ is a maximum along an image axis, and if that axis is the closest to the gradient
([`addMaximum`](EdgeDetector.cpp#L308-L351)). Canny [[1]](#ref-1) looks for the maximum along the gradient itself,
which needs strengths between pixels. Interpolating them is the main source of error on slanted edges [[3]](#ref-3),
and along an axis nothing is interpolated. If $a$, $b$ and $c$ are the strengths of the previous pixel, of this one
and of the next one, the parabola through them is highest at

```math
\eta = \frac{a - c}{2\,(a - 2b + c)}
```

from the pixel along the axis, which is at most half a pixel [[2]](#ref-2).

An edge exactly halfway between two pixels gives them the same strength, and must give one point, not two or none. A
linear ramp gives the same strength to a whole run of pixels. In both cases the point is in the middle of the run, if
the strength is lower on both sides, and its gradient is that of the middle pixel, or the mean of the two in the
middle. Two strengths are the same if they differ by less than $10^{-12}$ of the range of the image. This is more than
the rounding errors of the smoothing, which would otherwise make edges in constant areas, and far less than any
visible edge.

Two more pixels are needed on each side of a point, so there are none in the two outermost rows and columns.

## 4. The links

Let $P$ be the position of a point, $g$ its gradient and $t = (g_y, -g_x)$, along the contour. A link may go from $p$
to $q$, at most 2 pixels away along each axis, if

```math
t_p \cdot (P_q - P_p) > 0, \qquad t_q \cdot (P_q - P_p) > 0, \qquad g_p \cdot g_q > 0.
```

The first two say that $q$ is ahead of $p$ and $p$ behind $q$, and the third that the contour turns by less than 90
degrees. The option `linkCorners` drops the third, so that a curve also goes around a sharp corner.

All these links are sorted by length ([`possibleLinks`](EdgeDetector.cpp#L355-L393)), and taken in that order: a link
is made if $p$ has none ahead and $q$ none behind ([`followLinks`](EdgeDetector.cpp#L396-L449)). The result is a set
of curves without branches, open or closed, with the brighter side on the left if $y$ points up. It doesn't depend on
the order in which the pixels are visited, except between links of the same length.

## 5. The thresholds

Links with an end weaker than `lowThreshold` are removed. Of the curves that are left, those with a point at least as
strong as `highThreshold` are kept. The low threshold keeps a contour in one piece where it is weaker, and the high
one drops the curves that noise makes. A point without a link is dropped, so the shortest curve has two points.

On noise of standard deviation $s$, the strength is over $T$ at a pixel with a probability of
$e^{-T^2 / 2 \varsigma^2}$, where $\varsigma$ is about $1.41\,s$ without smoothing, $0.32\,s$ for $\sigma = 1$ and
$0.094\,s$ for $\sigma = 2$. A `highThreshold` of $5\,\varsigma$ therefore keeps a few pixels in a million.

## 6. Moving a point to the nearest edge

[`nearestOnNormal`](EdgeDetector.cpp#L472-L509) takes a point of a line and the normal of that line, and gives the
nearest places where a curve crosses the normal, up to a maximum distance. The point only moves across its line, and
lands between two edge points as well as on one. A curve that crosses the normal at less than 45 degrees doesn't
follow the line, and is ignored.

There are two places, one for each side that the bright part of the edge may be on. The bright side is on the left of a
curve, so the direction in which the curve crosses the normal tells them apart. The two sides of a thin thing, such as a
cable, are two such edges, and the caller chooses the same one for all the points of a line.

## 7. Accuracy

The table gives the distance between the points found and a straight edge between 0 and 100, blurred by a Gaussian of
standard deviation $b$, measured by the test [`edges.cpp`](../tests/lensdistortion/functional/edges.cpp) without
smoothing. This is the error of the method itself.

| Direction of the gradient | $b$ | Largest error | RMS error |
|---|---|---|---|
| 10° | 0.5 | 0.039 | 0.028 |
| 10° | 1 | 0.032 | 0.023 |
| 30° | 0.5 | 0.054 | 0.039 |
| 30° | 1 | 0.025 | 0.018 |
| 45°, a quarter of a pixel off the pixel centers | 1 | 0.013 | 0.013 |

With noise, on the same kind of edge ($b = 1$, 40 directions), points up to 3 pixels away were moved to the edge along
its normal. The errors left are, in pixels:

| Noise (standard deviation) | $\sigma$ | Largest error | RMS error |
|---|---|---|---|
| none | 1 | 0.02 | 0.01 |
| 2 % of the step | 1 | 0.08 | 0.03 |
| 10 % of the step | 1 | 0.45 | 0.13 |
| 10 % of the step | 1.5 | 0.45 | 0.10 |

## 8. Special cases

- **A NaN or infinite pixel** makes the smoothed image unknown as far as the kernel reaches. There is no edge there,
  nor up to two pixels further. The rest of the image doesn't change, and the positions are always finite.
- **An image under 5 pixels wide or high**, or without contrast, has no curve.
- **`sigma` at 0 or less** means no smoothing. A `lowThreshold` above `highThreshold` is taken as equal to it.
- **Ties.** Without smoothing, an image with few levels has many gradients at exactly 45 degrees, and many links of
  the same length. The $x$ axis then goes first, and the order of the pixels decides, so turning such an image changes
  some points and links. The points are on the same edges.

## 9. Cost

All the steps take a time proportional to the number of pixels, or of edge points, except the sorting of the links. On
an Apple M-series Mac and on one thread:

| Image | 1920 × 1080 | 4096 × 2160 |
|---|---|---|
| Smooth waves, 105,000 and 449,000 points | 20 ms | 90 ms |
| Noise everywhere, over the thresholds | 190 ms | 910 ms |

This is why the detector has no threads. It keeps two images in double precision and one of integers, 180 MB at 4096 ×
2160, and the links.

## 10. Sources

The method is Canny's [[1]](#ref-1) with the position of Devernay [[2]](#ref-2), as Grompone von Gioi and Randall
describe it [[3]](#ref-3): undivided differences, the axis closest to the gradient, the parabola, the nearest neighbor
within two pixels, and thresholds along the links.

Their program is under the AGPL, whose terms are stricter than this repository's. This code doesn't derive from it.
One side read the article and the program, and wrote a specification of the method in its own words, with test images
and expected results. The other side wrote this code from the specification, and has never opened the program. The
differences are choices that the specification leaves open:

- **Links** are made from the shortest to the longest. The published method visits the points in turn, and its result
  depends on the order of the visits.
- **The condition on a link** joins two: that $p$ and $q$ see each other ahead and behind, which the program uses, and
  that their gradients are less than 90 degrees apart, which the article uses. With `linkCorners`, it is the
  program's.
- **A run of equal strengths** gives its middle. The published method gives half a pixel after its first pixel.
- **Equal strengths** are judged relative to the range of the image, not with an absolute tolerance.
- **Infinite pixels** are taken as NaN.

## References

1. <a id="ref-1"></a>J. Canny, "A computational approach to edge detection", IEEE Transactions on Pattern Analysis and
   Machine Intelligence 8(6), 679-698, 1986, https://doi.org/10.1109/TPAMI.1986.4767851
2. <a id="ref-2"></a>F. Devernay, "A non-maxima suppression method for edge detection with sub-pixel accuracy", INRIA
   research report RR-2724, 1995, https://inria.hal.science/inria-00073970
3. <a id="ref-3"></a>R. Grompone von Gioi, G. Randall, "A Sub-Pixel Edge Detector: an Implementation of the
   Canny/Devernay Algorithm", Image Processing On Line 7, 347-372, 2017, https://doi.org/10.5201/ipol.2017.216
