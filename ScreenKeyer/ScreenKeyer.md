# ScreenKeyer: the algorithm

## TL;DR

ScreenKeyer pulls a matte from a blue or green screen by comparing each pixel with one screen
colour: the ratio of a weighted colour difference in the pixel to the same difference in the screen
colour is the amount of screen in the pixel. The despill subtracts that much screen colour, and the
matte is raised to the largest channel of the despilled colour, so the result is always a legal
premultiplied colour. A chain of matte operations (clip, rollback, despot, dilate, softness), masks,
crops and ten views complete the keyer.

## Summary

A pixel $X$ is compared with one screen colour $S$. The largest channel of $S$ is the *primary*
channel $p$, and the *saturation* of any colour is its primary channel minus a weighted mean of the
two others; Screen Balance $b$ chooses the weights. The key amount $k$ is the saturation of the
pixel divided by that of the screen colour. Screen Gain $g$ desaturates the screen colour towards
its grey mean, $S_g = \bar S + (S - \bar S)/g$, and scales the ratio, so that a gain above 1 keys
more. Alpha Bias and Despill Bias are colours that divide both the pixel and the screen colour
channel by channel before the key, which changes the weights where the screen is not a pure primary.
Three tuning gains scale the primary channel of the pixel along a smooth curve of its own value, so
that the shadows, the midtones and the highlights can be keyed more or less strongly.

The despilled colour is $`D = \max(0, X - k\,S_g)`$, a premultiplied colour, and the matte is the
larger of $1 - k$ and the largest channel of $D$. The *screen matte* is then processed: Clip Black
and Clip White stretch it, Clip Rollback restores the edges that the clip removed, Screen Despot
Black and White remove small spots, Screen Dilate grows or shrinks it by a sub-pixel distance, and
Screen Softness blurs it. Where a stage raises the matte, the Screen Replace method puts colour
back; where it lowers it, the colour is scaled with it. The inside mask blends towards an opaque
foreground, the outside mask removes colour and matte, and the source alpha can be added to the
inside mask or multiplied in. The crops replace the source outside a rectangle before everything
else. The views show the inputs, each matte, a colour-coded status image, or the result.

Everything is computed in floating point, on each pixel of the source's region of definition, with
operators that do not depend on how the host splits the image into tiles or threads. The known
limits are listed at the end: the sub-pixel grow operator is not monotone on grey mattes, and large
spatial sizes on large images are slow.

## Introduction

A colour-difference keyer separates a foreground from an evenly lit coloured screen with arithmetic
on each pixel, without a model of the foreground. Its strength is that the matte and the despill
come from the same number, the amount of screen in the pixel, so that semi-transparent edges, hair
and motion blur keep their colour once the screen is removed. Its weakness is that it needs a screen
of high saturation in one primary, and that foreground colours that contain that primary (cyan and
yellow on a green screen) become partly transparent; the biases and the tuning gains exist to
correct those cases.

The sections follow the order in which a render runs. Section 1 is the key and the despill, and
section 2 the tuning curve that enters the key. Section 3 is the processing of the screen matte,
section 4 the replace colours that its changes call for, and section 5 the inside and outside masks
and the source alpha. Section 6 lists the views, section 7 the crops and section 8 the pre-blur,
which changes only the image that the matte is computed from. Section 9 covers the degenerate
settings and non-finite values, and section 10 the known limitations. An appendix lists the
parameters with their defaults and ranges; the history of the method and the references close the
document. The code is in [ScreenKeyer.cpp](ScreenKeyer.cpp), and each section links to the functions
that implement it.

```mermaid
flowchart LR
    src[Source] --> crop[7. crops]
    crop --> key[1. key and despill]
    tune[2. tuning] --> key
    crop --> pre[8. pre-blur]
    pre -- matte of the blurred source --> proc
    key -- matte --> proc[3. clip, rollback, despot, dilate, softness]
    proc --> rep[4. replace colour]
    key -- despilled colour --> rep
    rep --> inm[5. inside mask]
    InM --> inm
    inm --> outm[5. outside mask]
    OutM --> outm
    outm --> sa[5. source alpha]
    sa --> views[6. views]
    Bg --> views
```

## 1. The key and the despill

### 1.1 Balance weights and saturation

Let $p$ be the index of the largest channel of the screen colour (after the bias of section 1.3; the
first one on a tie), $h$ the other channel with the larger screen value and $\ell$ the one with the
smaller value (the first of the two on a tie). The weights are

```math
w_p = 1, \qquad w_h = -b, \qquad w_\ell = -(1 - b),
```

and the saturation of a colour $Y$ is $\mathrm{sat}(Y) = \sum_i w_i Y_i$. At $b = 0$ the primary is
compared with the smaller of the two other screen channels, at $b = 1$ with the larger one, and at
$b = 0.5$ with their mean. Because the weights sum to 0, a grey has no saturation.

Each user edit of the Screen Colour sets the Screen Balance $b$ to 0.95 when the colour's blue
channel is larger than both its red and its green (compared in single precision, as entered), and to
0.5 otherwise, ties included. A change of the balance that this rule did not make turns on the
hidden boolean `balanceSet`, saved with the project, and while it is on the Screen Colour leaves the
balance alone (function [`changedParam`](ScreenKeyer.cpp#L2464-L2502)). The rule picks the default
from the kind of screen that was shot, blue or another colour, which the colour as entered tells; it
does not look at the biased colour that the key uses, since a bias corrects a colour cast for the
key rather than changing the kind of screen, and it is normally set after the screen colour.

No parameter enables, disables or hides another: the Despill Bias, for example, stays editable while
it is ganged with the Alpha Bias, and then has no effect.

### 1.2 Gain

Screen Gain $g$ (at least $10^{-4}$, so that a gain of 0 never divides by zero) desaturates the
screen colour towards its mean $\bar S$:

```math
S_g = \bar S + \frac{S - \bar S}{g}, \qquad
k = \max\left(0,\; g\,\frac{\mathrm{sat}(X)}{\mathrm{sat}(S_g)}\right).
```

Since the grey part of $S_g$ has no saturation, $\mathrm{sat}(S_g) = \mathrm{sat}(S)/g$, and a mix
$`X = t\,S`$ of the screen gets $k = g^2 t$: the gain acts twice on the matte, and the despill
subtracts the less saturated colour $S_g$.

The screen colour enters the key rounded to single precision, the precision of the images, so that a
pixel of that colour keys exactly to $k = 1$; at $g = 1$, $S_g$ is that rounded colour. The colour
as entered chooses the primary channel and its neighbours and decides whether the screen is grey
after the bias (section 1.3).

### 1.3 Biases

The Alpha Bias $B$ enters through the inverse of its channels, $\beta_i = 1/B_i$ (0 for a zero
channel): both $X$ and $S_g$ are multiplied by $\beta$ channel by channel before the saturations and
the choice of the primary. A positive scale of the bias changes nothing, so only its hue and its
sign matter. A negative grey bias makes the smallest channel of the screen colour the primary one,
and keys the opposite hue; a bias with a zero mean, such as $(1, -1, 0)$, follows the same rule. A
zero channel leaves that channel out of both saturations instead of dividing by zero. The despill
key $k_d$ is the same expression with the Despill Bias, or the alpha key $k$ itself when Use Alpha
Bias for Despill is on (the default).

### 1.4 Despill and matte

```math
D_i = \begin{cases} \max(0,\; X_i - k_d\,S_{g,i}) & k_d > 0, \\ X_i & \text{otherwise,} \end{cases}
\qquad
\alpha = \mathrm{clamp}\left(\max\left(1 - k,\; \max_i D_i\right), 0, 1\right).
```

$D$ is the foreground colour premultiplied by its coverage, and raising the matte to its largest
channel keeps it a legal premultiplied colour: a bright foreground that happens to contain the
screen's primary is never made more transparent than its own colour allows.

The code is the class [`ScreenKey`](ScreenKeyer.cpp#L884-L1030).

## 2. Tuning

The Shadow, Midtones and Highlights Gains $G_\text{low}$, $G_\text{mid}$, $G_\text{high}$ scale the
primary channel of the pixel in the numerator of both keys:

```math
\mathrm{sat}'(X) = \mathrm{sat}(X) + \bigl(G(X_p) - 1\bigr)\,X_p,
```

with the bias applied to both terms as in section 1.3, and $X_p$ the unbiased primary channel
clamped to $[0, 1]$. The screen colour's saturation is not tuned, so a gain above 1 at a level keys
the pixels of that level more.

The curve $G$ is a uniform cubic B-spline in a warped level $u \in [0, 1]$: the warp is piecewise
linear and takes the levels $0, \mu/2, \mu, (1 + \mu)/2, 1$ ($\mu$ is Mid Tones At) to
$u = 0, \tfrac14, \tfrac12, \tfrac34, 1$, and the control values are $G_\text{low}$ up to $u = 0$,
the mean of $G_\text{low}$ and $G_\text{mid}$ at $\tfrac14$, $G_\text{mid}$ at $\tfrac12$, the mean
of $G_\text{mid}$ and $G_\text{high}$ at $\tfrac34$ and $G_\text{high}$ from $u = 1$. The curve is
sampled on a table of $n = 1024$ entries, whose knots are the entries $\lfloor n q \rfloor$ of the
five levels, and read with linear interpolation at $`(n - 1)\,X_p`$ (function
[`tuningTable`](ScreenKeyer.cpp#L862-L881)). All gains at 1 give $G = 1$.

## 3. Screen matte processing

The matte $\alpha$ goes through five stages, in this order; each is skipped at its default. The
spatial sizes (these stages' and the pre-blur's of section 8) are numbers of pixels at full
resolution: a size $s$ acts as $`s\,\sigma`$ pixels along both axes, where $\sigma$ is the render
scale (function [`sizeScale`](ScreenKeyer.cpp#L1949-L1959)), whatever the pixel aspect ratio of the
Source or of the project, as in openfx-misc's CImg filters. The operators stay isotropic, with one
radius.

1. **Clip Black and Clip White** ($c_\text{lo}$, $c_\text{hi}$) stretch the matte linearly:
   $\alpha_c = \mathrm{clamp}((\alpha - c_\text{lo})/(c_\text{hi} - c_\text{lo}), 0, 1)$, and 0
   where the two levels are equal (Clip Black above Clip White inverts the matte).
2. **Clip Rollback** $r$ restores the edges that the clip removed (formula below).
3. **Screen Despot Black** closes the matte (a dilation, then an erosion, by its size), and **Screen
   Despot White** opens it (an erosion, then a dilation).
4. **Screen Dilate** grows (positive) or shrinks (negative) the matte.
5. **Screen Softness** blurs it.

### 3.1 The grow operator

Dilation, erosion, the despots and the rollback share one sub-pixel operator,
$\mathrm{grow}(\alpha, r)$, function [`grow`](ScreenKeyer.cpp#L1272-L1421), with its kernel built by
[`growKernel`](ScreenKeyer.cpp#L1165-L1244). A neighbour at offset $j$ has the weight
$w_j = \mathrm{clamp}(|r| + 1 - \lVert j \rVert, 0, 1)$: full weight inside the radius, a linear
fall-off over the next pixel; the centre has the weight 1. The value $v$ of a pixel is a chain of
lerps that starts at 0 and visits the offsets one at a time, each reading the unprocessed matte:

```math
v \leftarrow 0, \qquad v \leftarrow \max\bigl(v,\; v + w_j\,(\alpha_j - v)\bigr) \quad \text{for each offset } j \text{ in turn.}
```

The offsets come in raster order, $\Delta y$ then $\Delta x$ ascending (row 0 at the bottom), except
that from $|r| = 1.5$ up the offsets of a core rectangle $|\Delta y| \le h_y$, $|\Delta x| \le h_x$
come first, with

```math
h_y = \lfloor |r| / \sqrt{2} \rfloor, \qquad h_x = \Bigl\lfloor \sqrt{r^2 - h_y^2} \Bigr\rfloor,
```

the widest rectangle of offsets whose corner lies within $|r|$, all of weight 1: 1 by 1 (in
half-sizes) at 1.5 and 2, 1 by 2 at 2.5, 2 by 2 at 3 and 3.5, 2 by 3 at 4. The order within the core
does not matter, since every weight there is 1. Neighbours outside the image are skipped, and so is
an offset whose left ($\Delta x - 1$) or lower ($\Delta y - 1$) kernel neighbour has a larger weight
and a matte value at least $\alpha_j$: that neighbour already counted the same edge. A negative $r$
is the same operator on $1 - \alpha$.

The figure shows the kernel at $r = 2.5$: the large number in each cell is its place in the chain,
and the small number and the shade its weight. The 15 offsets of the core rectangle (outlined:
$h_y = 1$, $h_x = 2$) come first, all of weight 1, in raster order; the 22 others follow in raster
order from the bottom row up, the last offsets of weight 1 among them, and the fractional weights of
the ring around them.

![A 9 by 9 grid of offsets around the centre for a grow of 2.5. The 37 offsets of positive weight
are shaded by their weight and numbered in visiting order: 1 to 15 fill the outlined core
rectangle of 3 rows and 5 columns around the centre, and 16 to 37 the rows below and above it and
the cells left and right of it, row by row from the bottom up, with weights from 0.34 to
1.](doc/grow-kernel.png)

*The grow kernel at a size of 2.5: visiting order (large numbers) and weights (small numbers and
grey levels). The figure is made by [doc/figures.py](doc/figures.py) from the formulas of
`growKernel`.*

The skip is part of the operator's sub-pixel design. The chain alone is a union of the neighbours'
weights: on a straight binary edge, the three neighbours $(-1, -1)$, $(-1, 0)$ and $(-1, 1)$ all see
the edge, and the pixel just past it overshoots its sub-pixel coverage. At $r = 0.75$, that pixel is
0.834 with the skip and 0.890 without it, where the coverage is 0.75. The price is that the operator
is not strictly monotone on grey mattes: with $r = 1.7$, a pixel whose neighbours at $(2, 0)$ and
$(2, 1)$ are 0.99 and 1 is 0.835, and raising the first one to 1 lowers it to 0.700.

The value of each pixel depends only on its neighbourhood, so the result does not depend on how the
image is split between tiles or threads. Shortcuts give the same values up to the rounding of the
last lerp: where the matte is uniform over the kernel's square, the result is that value (the
centre, of weight 1, sets it and no later lerp moves it); where $|r|$ reaches across the whole image
(at least its diagonal), every weight is 1 and the result is the image's maximum; the offsets that
come first, of weight 1, are never skipped, so their part of the chain is the maximum of the matte
over them, which one sliding maximum per kernel row gives (function
[`slidingExtremum`](ScreenKeyer.cpp#L1054-L1086)); and once $v$ reaches the largest value of the
kernel's square, no later lerp can move it, so the chain stops there. A kernel window of more than
about four million offsets (a size of about 1000 pixels that does not cover the image) is refused
with an error message instead of a render.

### 3.2 Rollback

With $\alpha_b = \mathrm{clamp}((\alpha - c_\text{lo})/(1 - c_\text{lo}), 0, 1)$ the matte clipped
at Clip Black only, and $\alpha_{cc}$ the clipped matte with the black clip applied a second time,

```math
\alpha_r = \max\left(\min\bigl(\mathrm{grow}(\alpha_c, -r),\, \alpha_{cc}\bigr),\;
\min\bigl(\max(\mathrm{grow}(\alpha_b, r),\, \alpha_{cc}),\, \alpha\bigr)\right).
```

The clipped matte is eroded by $r$, and around it the unclipped matte comes back, up to the larger
of the black-clipped matte dilated by $r$ and the twice-clipped matte $\alpha_{cc}$, which is not
dilated. $\alpha_{cc}$ matters only when both clip levels are set: with Clip Black at 0 it equals
$\alpha_c$, and with Clip White at 1 it never exceeds $\alpha_b$, so with one level the restored
term is the dilated black-clipped matte alone. Without a clip there is nothing to roll back.

The formula is the same at every size, so the rollback is continuous in its size and treats both
sides of an edge alike. The code is the function [`processMatte`](ScreenKeyer.cpp#L1625-L1693),
which runs all the stages of this section in order.

### 3.3 Softness

Screen Softness $s$ is three passes of a box of radius $\rho = s/3$ along each axis. The box of real
radius $\rho$ has the weight 1 on $|i| \le \lfloor \rho \rfloor$ and $\rho - \lfloor \rho \rfloor$
on the next pixel, normalised to a sum of 1; outside the image, the matte repeats its edge
(functions [`boxPass`](ScreenKeyer.cpp#L1432-L1472) and [`blurPlane`](ScreenKeyer.cpp#L1489-L1580)).
Three passes of a box give a smooth, nearly Gaussian bell, of variance $\rho(\rho + 1)$ for an
integer $\rho$, with a compact support of $3\lceil \rho \rceil$ pixels on each side, as the figure
shows.

![The profiles of the Screen Softness blur for softness 0.5, 1, 2 and 5: three passes of a box of
radius softness / 3 give bells that widen and flatten as the softness grows.](doc/softness-kernel.png)

*The weights of the softness blur along one axis, for four softness values. The figure is made by
[doc/figures.py](doc/figures.py) from the formulas of `boxPass` and `blurPlane`.*

The radius holds while $\rho$ is at most the image size less one along that axis. Past it, the box
acts as if $\rho$ were that size less one, with each pass repeating the edge of its own input. This
is a bound: past the image size, a box with repeated edges only adds weight to the edge pixels, and
its limit would be the mean of the two edges rather than of the image, so the bound keeps the widest
useful blur. Real settings never reach it (it starts above a softness of 5757 on a 1920-pixel axis).
The passes along $y$ run first, then those along $x$, each with a running sum: the box passes along
the two axes commute, so this is the same blur up to rounding. A blur that would need a margin of
more than about four million pixels along an axis is refused with an error message instead of a
render.

## 4. Replace colours

Where a stage raises the matte from $a$ to $`a' \gt a`$, by $\Delta = a' - a$, colour is added to
the despilled colour $C$ (which starts as $D$); where it lowers it, $C$ is scaled by $a'/a$ (0 where
$a = 0$). With $R$ the replace colour and a bar for the mean of the three channels:

| Method | $`\Delta \gt 0`$ |
|---|---|
| None | $C$ (and no scaling where the matte is lowered) |
| Source | $`C + \Delta\,(X - D)/(1 - a)`$: the removed spill, in proportion |
| Hard Colour | $`C + \Delta\,R`$ |
| Soft Colour | $`C + \Delta\,\hat R\,\sigma`$, with $\hat R = R/\bar R$, or $(1, 1, 1)$ when $\bar R = 0$ |

Soft Colour gives the replace colour the brightness of the spill that the despill removed, the mean
$\overline{X - D}$ over the three channels. Where the despill key $k_d$ is at most 1, it takes its
magnitude, $\sigma = |\overline{X - D}|$, so that a pixel darker than the screen colour, whose
despill clips some channels at 0, still gets colour back; above 1 it takes the signed mean,
$\sigma = \overline{X - D}$. The same rule holds for the inside replace. After the replace, the
screen matte is legalised once more, $\alpha_1 = \mathrm{clamp}(\max(\alpha_s, \max_i C_i), 0, 1)$,
where $\alpha_s$ is the processed matte (function [`replaceColour`](ScreenKeyer.cpp#L1742-L1798)).

## 5. Masks and source alpha

The inside mask $m_i$ is the InM input's luminance (the mean of R, G and B), inverted luminance,
alpha or inverted alpha, clamped to $[0, 1]$; it is 0 outside the input's region of definition and
where it is NaN. It blends the result towards the opaque pixel that the Inside Replace method makes
from the despill key alone, $a_0 = \mathrm{clamp}(1 - k_d, 0, 1)$:

```math
C_\text{in} = \mathrm{replace}(D, X;\; a_0 \to 1), \qquad
C_2 = (1 - m_i)\,C + m_i\,C_\text{in}, \qquad \alpha_2 = \alpha'_s + m_i\,(1 - \alpha'_s), \quad
\alpha'_s = \mathrm{clamp}(\alpha_s, 0, 1).
```

The mask adds to the processed matte $\alpha_s$ (the clipped matte without processing), not to the
Screen Matte view's $\alpha_1 = \max(\alpha_s, \max_i C_i)$: the despilled colour raises the alpha
only in the final matte below. The two differ where the despilled colour is above the clipped matte,
which a Clip Black makes common.

The outside mask $m_o$ (OutM, the same rules) then removes colour and matte,
$`C_3 = (1 - m_o)\,C_2`$ and $`\alpha_3 = (1 - m_o)\,\alpha_2`$, so it wins where both masks are
set. Source Alpha $a_s$ is ignored by default; Add To Inside Mask replaces $m_i$ by
$m_i + a_s(1 - m_i)$ (by $a_s$ without InM), with the source alpha as it is: the sum is not clamped,
and only a negative, NaN or infinite one gives 0. Above 1, the inside mask extrapolates the colour
and raises the alpha above 1, and the Status view's blue weight is not capped at 1 either: a source
alpha outside $[0, 1]$ is the user's choice, which the keyer passes on. Normal multiplies $C_3$ and
$\alpha_3$ by $\min(a_s, 1)$, or by 1 where $a_s$ is NaN or infinite. A negative source alpha is not
clamped: the colour and the alpha go negative. The final matte is raised a last time to the colour,
capped at 1: $\alpha_f = \max(\alpha_3, \min(\max_i C_{3,i}, 1))$. Within $[0, 1]$ this is a clamp
of $\max(\alpha_3, \max_i C_{3,i})$; $\alpha_3$ leaves $[0, 1]$ only through the source alpha, above
1 with Add To Inside Mask and below 0 with Normal, and $\alpha_f$ keeps it. The code of this section
and the next is in the function [`render`](ScreenKeyer.cpp#L2013-L2390).

## 6. Views

| View | RGB | A |
|---|---|---|
| Source | the cropped source | its alpha |
| Source Alpha | $a_s$ as grey | 1 |
| Screen Matte | $\alpha_1$ as grey | 1 |
| Inside Mask | the raw inside mask as grey; with Add To Inside Mask, the $m_i + a_s(1 - m_i)$ (or $a_s$) that the matte uses | 1 |
| Outside Mask | the raw component as grey | 1 |
| Combined Matte | $\alpha_f$ as grey | 1 |
| Status | see below | 1 |
| Intermediate Result | the source colour $X$ | $\alpha_f$ clamped to $[0, 1]$ |
| Final Result | $C_3$; with Unpremultiply Result, $C_3/\alpha_f$ | $\alpha_f$ |
| Composite | $`C_3 + (1 - \alpha_f)\,\text{Bg}`$ | $`\alpha_f + (1 - \alpha_f)\,\text{Bg}_a`$ |

Status starts from black where $\alpha_f \le \varepsilon = 2^{-15}$, white where
$\alpha_f \ge 1 - \varepsilon$ and grey elsewhere, then blends towards green by the raise of the
screen matte processing $\alpha_s - \alpha$, towards blue by $m_i(1 - a_0)$, and towards dark red
$(0.25, 0, 0)$ by $m_o$ where $`\alpha_2 \gt 0`$ and, with Source Alpha Normal, by
$1 - \min(a_s, 1)$ (0 where $a_s$ is NaN or infinite) where the matte before it is positive. Each
amount is clamped to $[0, 1]$, except the blue one, which is only skipped where it is not positive:
with Add To Inside Mask, the inside mask can be above 1, and the blue blend then extrapolates.
Unpremultiply Result divides every pixel with $|\alpha_f| \ge 2^{-24}$, however small (a negative
alpha from Source Alpha Normal included), and leaves the colour 0 below it: $2^{-24}$ is the spacing
of single-precision values just below 1, so a smaller $\alpha_f$ is a rounding residue of the key
(on a pixel within a rounding of the screen colour, for example) rather than a coverage, and
dividing by it would blow the residue up into a colour.

The Source, Source Alpha, Inside Mask and Outside Mask views don't compute the matte: a size that
the screen matte processing refuses (sections 3.1 and 3.3) fails only in the other views.

## 7. Source crops

Left, Right, Bottom and Top are fractions of the source's width and height. Along an axis of $n$
pixels, with lo and hi the smaller and the larger of the two bounds, the kept pixels are
$`\lfloor \text{lo}\,n \rfloor \le i \lt \lfloor \text{hi}\,n \rfloor`$; equal bounds, or an empty
span, do not crop that axis. Outside them, X Method and Y Method give the Edge Colour (alpha
included), the nearest kept pixel (Repeat), the mirror image with the edge pixel repeated (Reflect),
or the kept span repeated periodically (Wrap). A pixel outside on an axis whose method is Colour
takes the Edge Colour (function [`cropSource`](ScreenKeyer.cpp#L795-L817)).

With a crop, the spatial operators of section 3 run on the kept rectangle as on an image of its own,
so that they see the kept pixels only, with the edges of the rectangle as image edges. The crop
methods then map the processed matte outside the rectangle, as they map the source. The pixels that
the Colour method fills are not processed: their screen matte is the key of the Edge Colour's red,
green and blue (section 1, unblurred), clipped by Clip Black and Clip White, the value that they
have with every spatial size at 0 (function [`cropProcessMatte`](ScreenKeyer.cpp#L1701-L1735)). So
the fill does not depend on the spatial sizes, and an Edge Colour equal to the Screen Colour keys
away. The replace colours there see only the change that the clip makes, and the Edge Colour's alpha
is their source alpha (section 5).

## 8. Pre-blur

Screen PreBlur changes only the matte: the source is blurred with the kernel of section 3.3 (black
outside the image, and with no limit on $\rho$ but the margin of section 3.3), and the matte that
enters section 3 is made from the blurred source $\tilde X$. Without spatial processing (no
rollback, despot, dilate or softness), it is the key of the blurred source legalised with the
despilled colour of the unblurred one, $\mathrm{clamp}(\max(1 - k(\tilde X), \max_i D_i), 0, 1)$, so
that a pre-blur alone never makes an opaque foreground pixel transparent. With spatial processing,
it is the whole matte of the blurred source,
$\mathrm{clamp}(\max(1 - k(\tilde X), \max_i \tilde D_i), 0, 1)$, which the operators then shape.
The despill, the replace colours and the masks use the unblurred source in both cases, so grain is
smoothed out of the matte without softening the colour.

With a crop and no spatial processing, the pre-blur runs on the cropped source over the whole image,
so the kept pixels near the crop's edge see the pixels that the crop method puts outside it (the
Edge Colour, or the repeated, reflected or wrapped pixels). The crop methods then map its matte
outside the kept rectangle: the pixels that a Colour method fills key from the unblurred Edge
Colour, and a pixel outside on a Repeat, Reflect or Wrap axis takes the blurred matte of the kept
pixel that the crop method maps it to (the nearest one for Repeat). A Clip Rollback above 0 counts
as spatial processing, with or without a clip.

## 9. Edge cases

A biased screen colour $\beta S_g$ whose channels are exactly equal, a grey or black screen without
bias included, has no saturation: ScreenKeyer then keys nothing, and the result is the source with
an alpha of 1 ($(0.5, 0.5, 0.5 + 10^{-7})$ already keys). So does a screen colour that is not grey
but whose weighted saturation $\mathrm{sat}(\beta S_g)$ is exactly 0 at the chosen balance (such as
(0.1, 0.7, 0.7) at a balance of 1), for the alpha key and for the despill key alike: with nothing to
compare, no pixel is keyed. Negative screen components follow the equations. A Screen Gain of 0 or
below keys as $10^{-4}$, and a zero bias channel drops that channel from the key. Clip Black equal
to Clip White gives a matte of 0.

A NaN in the source gives a NaN key: that channel and the matte stay NaN, the other channels pass
through, and Status is grey. With a pre-blur and no other spatial stage, the matte is that of the
blurred source, which counts the NaN channel as 0, raised to the despilled colour without its NaN
channel, so it is finite there. Every maximum of a matte and colour channels (the legalised mattes
of sections 1.4 and 4, the final alpha of section 5) raises the matte $m$ to each channel in turn,
$`C_i \gt m`$ ? $C_i$ : $m$ (function [`chainMax`](ScreenKeyer.cpp#L365-L374)), so a NaN channel
drops out and a NaN matte stays NaN. Under spatial processing (a rollback, a despot, a dilate or a
softness), a NaN matte counts as 1, an opaque pixel, both in the operators and in the matte that the
replace colours start from: it does not spread to its neighbours, the processed matte, the Screen
Matte view and the final alpha there are finite, and the colour keeps NaN only in the source's NaN
channels. The pre-blur and the softness count a NaN channel as 0, and opposite infinities within one
blur window give 0 there, so neither spreads a NaN. An infinite primary channel keys the pixel to
transparent black; an infinite other channel gives a key of 0. NaN in a mask counts as 0.

## 10. Known limitations

The grow operator of section 3.1 is not monotone on grey mattes, because of its skip: raising a
neighbour can lower the result (section 3.1 gives an example), and the despots and the rollback
inherit that. The matte processing is not reversible either: a despot of the opposite polarity
(Despot Black on an isolated white pixel) changes the spot instead of keeping it. The rollback with
both clip levels restores at most the twice-clipped matte $\alpha_{cc}$ outside the reach of the
dilated black-clipped matte, so on grey steps the pixel just left of a higher step can keep the
unclipped matte where the clipped one is larger.

Near the matte's edges, the grow costs about $2|r|$ steps per pixel for the offsets of weight 1 (one
sliding maximum per kernel row) plus the ordered chain over the ring of fractional weights, about
$2\pi |r|$ offsets; the uniform areas take the shortcut of section 3.1, and the despots and the
rollback run it twice, so large sizes on large images are still slow. A host that renders in tiles
repeats, for each tile, the processing of the tile's surroundings within the reach of the sizes;
with a crop and any spatial stage or pre-blur, each render processes the whole image.

ScreenKeyer's results do not depend on the number of render threads or on the tiles: every operator
computes each pixel from its neighbourhood alone.

## Appendix: the parameters

The parameters, in the order of the panel, with their script names, defaults and ranges. A size is a
distance in pixels at full resolution (section 3). Its slider spans 0 to 50 (-50 to 50 for Screen
Dilate), or 0.028 of the source format's width on the hosts that let a plug-in change a slider's
range, and any value above it is used.

| Parameter (script name) | Default | Range | Section |
|---|---|---|---|
| View (`show`) | Final Result | the ten views | 6 |
| Unpremultiply Result (`unpremultiply`) | off | | 6 |
| Screen Colour (`screenColor`) | (0, 0, 0) | any | 1.1 |
| Screen Gain (`screenGain`) | 1 | 0 and up (slider 0 to 2) | 1.2 |
| Screen Balance (`screenBalance`) | 0.5 | 0 to 1 | 1.1 |
| Alpha Bias (`alphaBias`) | (0.5, 0.5, 0.5) | any | 1.3 |
| Despill Bias (`despillBias`) | (0.5, 0.5, 0.5) | any | 1.3 |
| Use Alpha Bias for Despill (`despillBiasIsAlphaBias`) | on | | 1.3 |
| Balance Set (`balanceSet`, hidden) | off | | 1.1 |
| Screen PreBlur (`screenPreBlur`) | 0 | a size | 8 |
| Clip Black (`screenClipMin`) | 0 | 0 to 1 | 3 |
| Clip White (`screenClipMax`) | 1 | 0 to 1 | 3 |
| Clip Rollback (`screenClipRollback`) | 0 | a size | 3.2 |
| Screen Dilate (`screenDilate`) | 0 | a signed size | 3.1 |
| Screen Softness (`screenSoftness`) | 0 | a size | 3.3 |
| Screen Despot Black (`screenDespotBlack`) | 0 | a size | 3 |
| Screen Despot White (`screenDespotWhite`) | 0 | a size | 3 |
| Screen Replace (`screenReplace`) | Soft Colour | None, Source, Hard Colour, Soft Colour | 4 |
| Screen Replace Colour (`screenReplaceColor`) | (0.5, 0.5, 0.5) | any | 4 |
| Mid Tones At (`midPoint`) | 0.5 | 0 to 1 | 2 |
| Shadow Gain (`shadowGain`) | 1 | 0 and up (slider 0 to 2) | 2 |
| Midtones Gain (`midtonesGain`) | 1 | 0 and up (slider 0 to 2) | 2 |
| Highlights Gain (`highlightsGain`) | 1 | 0 and up (slider 0 to 2) | 2 |
| Source Alpha (`sourceAlphaHandling`) | Ignore | Ignore, Add To Inside Mask, Normal | 5 |
| Inside Replace (`insideReplace`) | Soft Colour | as Screen Replace | 5 |
| Inside Replace Colour (`insideReplaceColor`) | (0.5, 0.5, 0.5) | any | 5 |
| X Method, Y Method (`cropXMethod`, `cropYMethod`) | Colour | Colour, Repeat, Reflect, Wrap | 7 |
| Edge Colour (`cropEdgeColor`) | (0, 0, 0, 0) | 0 to 1 | 7 |
| Left, Right (`cropLeft`, `cropRight`) | 0, 1 | 0 to 1 | 7 |
| Bottom, Top (`cropBottom`, `cropTop`) | 0, 1 | 0 to 1 | 7 |
| InM Component, OutM Component (`insideComponent`, `outsideComponent`) | None | None, Luminance, Inverted Luminance, Alpha, Inverted Alpha | 5 |

## History

The colour-difference process comes from film: Petro Vlahos's blue-screen process replaced the blue
record of the foreground by the green record plus a colour-difference mask [[1]](#ref-1), and his
later electronic version [[2]](#ref-2) is the form that Smith and Blinn analyse [[3]](#ref-3).
ScreenKeyer applies the same colour difference to digital images, with one ratio that gives both the
matte and the despill; its equations and operators are openfx-misc's own.

## References

<a id="ref-1"></a>[1] P. Vlahos, "Composite color photography", US patent 3,158,477, 1964,
[patents.google.com/patent/US3158477A](https://patents.google.com/patent/US3158477A/en).

<a id="ref-2"></a>[2] P. Vlahos, "Electronic composite photography", US patent 3,595,987, 1971,
[patents.google.com/patent/US3595987A](https://patents.google.com/patent/US3595987A/en).

<a id="ref-3"></a>[3] A. R. Smith and J. F. Blinn, "Blue screen matting", Proceedings of SIGGRAPH 96,
pp. 259-268, 1996, [doi:10.1145/237170.237263](https://doi.org/10.1145/237170.237263).
