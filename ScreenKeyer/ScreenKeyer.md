# ScreenKeyer: the algorithm

## TL;DR

ScreenKeyer pulls a matte from a blue or green screen by comparing each pixel with one screen
colour: the ratio of a weighted colour difference in the pixel to the same difference in the screen
colour is the amount of screen in the pixel. The despill subtracts that much screen colour, and the
matte is raised to the largest channel of the despilled colour, and the final alpha to the result's,
so that a result colour within $[0, 1]$ is a legal premultiplied colour. A chain of matte operations
(clip, rollback, despot, dilate, softness), masks, crops and ten views complete the keyer.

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
Screen Softness blurs it. Where the processing (the pre-blur included) raises the matte, the Screen
Replace method puts colour back; where it lowers it, the colour is scaled with it. The inside mask
blends towards an opaque foreground, the outside mask removes colour and matte, and the source alpha
can be added to the inside mask or multiplied in. The crops replace the source outside a rectangle
before everything else. The views show the inputs, each matte, a colour-coded status image, or the
result.

Everything is computed in floating point, on each pixel of the source's region of definition, with
operators that compute each pixel from its neighbourhood alone, so that the result does not depend
on how the host splits the image into tiles or threads. The known limits are listed at the end: the
sub-pixel grow operator is not monotone on grey mattes, and large spatial sizes on large images are
slow.

## Introduction

<a id="cite-intro"></a>A colour-difference keyer separates a foreground from an evenly lit coloured
screen with arithmetic on each pixel, without a model of the foreground. The method comes from Petro
Vlahos's film process [[1]](#ref-1) and its electronic version [[2]](#ref-2), whose formulas Smith
and Blinn analyse [[3]](#ref-3); the History at the end of the document traces that lineage. Its
strength is that the matte and the despill come from the same number, the amount of screen in the
pixel, so that semi-transparent edges, hair and motion blur keep their colour once the screen is
removed. Its weakness is that it needs a screen of high saturation in one primary, and that
foreground colours that contain that primary (cyan and yellow on a green screen) become partly
transparent; the biases and the tuning gains exist to correct those cases.

Sections 1 to 6 follow the main path of a render. Section 1 is the key and the despill, and section
2 the tuning curve that enters the key. Section 3 is the processing of the screen matte, section 4
the replace colours that its changes call for, and section 5 the inside and outside masks and the
source alpha. Section 6 lists the views. Sections 7 and 8 then cover the crops and the pre-blur,
which run first but only change the image that the key and the matte see: they are easier to follow
once the main path is known. Section 9 covers the degenerate settings and non-finite values, and
section 10 the known limitations. An appendix lists the parameters with their defaults and ranges;
the history of the method and the references close the document. The code is in
[ScreenKeyer.cpp](ScreenKeyer.cpp), and each section links to the functions that implement it.

The diagram shows how the stages feed each other; each box carries the number of its section.

```mermaid
flowchart LR
    src[Source] --> crop[7. crops]
    crop --> key[1. key and despill]
    tune[2. tuning] --> key
    crop --> pre[8. pre-blur]
    pre -- matte of the blurred source --> proc
    key -- matte, without a pre-blur --> proc[3. clip, rollback, despot, dilate, softness]
    proc -- processed matte --> rep[4. replace colour]
    key -- despilled colour and unprocessed matte --> rep
    rep --> inm[5. inside mask]
    InM --> inm
    inm --> outm[5. outside mask]
    OutM --> outm
    outm --> sa[5. source alpha]
    sa --> views[6. views]
    Bg --> views
```

The crops replace the source outside a rectangle, and everything after them sees the cropped source.
The key and the despill give two things: the despilled colour, and the matte that the processing of
section 3 starts from. With a pre-blur, the processing starts instead from the matte of the blurred
source, so the pre-blur feeds only the matte: the despilled colour always comes from the unblurred
source. The replace of section 4 then compares the processed matte with the matte of the unblurred
source, so it puts back colour for every change of the matte, the pre-blur's included. The masks,
the source alpha and the views follow in that order, and the Bg input is used only by the Composite
view.

A step-by-step tutorial, [ScreenKeyer: a tutorial on Tears of Steel plates](ScreenKeyer-tutorial.md),
keys green-screen shots of Tears of Steel, from picking the screen colour to the composite.

## 1. The key and the despill

### 1.1 Balance weights and saturation

Let $p$ be the index of the largest channel of $\beta S_g$, the gained and biased screen colour as
entered (sections 1.2 and 1.3; the first one on a tie), $h$ the other channel with the larger value
and $\ell$ the one with the smaller value (the first of the two on a tie). The weights are

```math
w_p = 1, \qquad w_h = -b, \qquad w_\ell = -(1 - b),
```

and the saturation of a colour $Y$ is $\mathrm{sat}(Y) = \sum_i w_i Y_i$. The key takes the
saturations of the biased colours: $\mathrm{sat}(\beta X)$ of the pixel and
$\mathrm{sat}(\beta S_g)$ of the screen colour, where $\beta$ is the inverse of the Alpha Bias,
channel by channel (section 1.3; a grey at the default bias). At $b = 0$ the primary is compared
with the smaller of the two other channels, at $b = 1$ with the larger one, and at $b = 0.5$ with
their mean. Because the weights sum to 0, a grey has no saturation; with a grey bias (the default),
a grey colour stays grey once biased, so it has none either.

Each user edit of the Screen Colour sets the Screen Balance $b$ to 0.95 when the colour's blue
channel is larger than both its red and its green (compared in single precision, as entered), and to
0.5 otherwise, ties included. A change of the balance that this rule did not make turns on the
hidden boolean `balanceSet`, saved with the project, and while it is on the Screen Colour leaves the
balance alone (function [`changedParam`](ScreenKeyer.cpp#L2655-L2691)). The rule picks the default
from the kind of screen that was shot, blue or another colour, which the colour as entered tells; it
does not look at the biased colour that the key uses, since a bias corrects a colour cast for the
key rather than changing the kind of screen, and it is normally set after the screen colour.

### 1.2 Gain

Screen Gain $g$ (at least $10^{-4}$, so that a gain of 0 never divides by zero) desaturates the
screen colour towards its mean $\bar S$:

```math
S_g = \bar S + \frac{S - \bar S}{g}, \qquad
k = \max\left(0,\; g\,\frac{\mathrm{sat}(\beta X)}{\mathrm{sat}(\beta S_g)}\right).
```

With a grey bias (the default), the grey part $\beta \bar S$ of $\beta S_g$ has no saturation, so
$\mathrm{sat}(\beta S_g) = \mathrm{sat}(\beta S)/g$, and a mix $`X = t\,S`$ of the screen gets
$k = g^2 t$: the gain acts twice on the matte, and the despill subtracts the less saturated colour
$S_g$. With another bias, the grey part has a saturation of its own, and

```math
\mathrm{sat}(\beta S_g) = \bar S \sum_i w_i \beta_i + \frac{\mathrm{sat}\bigl(\beta (S - \bar S)\bigr)}{g},
```

so the gain also changes the key through that grey part.

The screen colour enters the key rounded to single precision, the precision of the images, so that a
pixel of that colour keys exactly to $k = 1$ at a gain of 1; at $g = 1$, $S_g$ is that rounded
colour. The colour as entered chooses the primary channel and its neighbours and decides whether the
screen is grey after the bias (section 1.3).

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

A channel where $S_g$ is 0 is not subtracted: $D_i = \max(0, X_i)$ there, even for an infinite
key, and an infinite channel minus an infinite amount of screen gives 0.

$D$ is the foreground colour premultiplied by its coverage, and raising the matte to its largest
channel keeps it a legal premultiplied colour: a bright foreground that happens to contain the
screen's primary is never made more transparent than its own colour allows.

The code is the class [`ScreenKey`](ScreenKeyer.cpp#L950-L1085).

## 2. Tuning

The Shadow, Midtones and Highlights Gains $G_\text{low}$, $G_\text{mid}$, $G_\text{high}$ scale the
primary channel of the pixel in the numerator of both keys:

```math
\mathrm{sat}'(X) = \mathrm{sat}(\beta X) + \bigl(G(\mathrm{clamp}(X_p, 0, 1)) - 1\bigr)\,\beta_p X_p,
```

with $X_p$ the unbiased primary channel of the pixel. Only the argument of $G$ is clamped (a NaN
reads as 0 there); the factor $\beta_p X_p$ is the raw channel, biased. The screen colour's
saturation is not tuned, so a gain above 1 at a level keys the pixels of that level more.

The curve $G$ is a uniform cubic B-spline in a warped level $u \in [0, 1]$: the warp is piecewise
linear and takes the levels $0, \mu/2, \mu, (1 + \mu)/2, 1$ ($\mu$ is Mid Tones At) to
$u = 0, \tfrac14, \tfrac12, \tfrac34, 1$, and the control values are $G_\text{low}$ up to $u = 0$,
the mean of $G_\text{low}$ and $G_\text{mid}$ at $\tfrac14$, $G_\text{mid}$ at $\tfrac12$, the mean
of $G_\text{mid}$ and $G_\text{high}$ at $\tfrac34$ and $G_\text{high}$ from $u = 1$. The curve is
evaluated at the warped level of each pixel's $\mathrm{clamp}(X_p, 0, 1)$, with no table (class
[`TuningCurve`](ScreenKeyer.cpp#L872-L947)), so that the curve is placed at the levels that Mid
Tones At sets. For $0 \lt \mu \lt 1$, white gets
$G(1) = \tfrac1{12} G_\text{mid} + \tfrac{11}{12} G_\text{high}$, the weights of the B-spline around
$u = 1$. At $\mu = 1$ the levels $\mu$ to 1 coincide and white takes $u = \tfrac12$,
$G(1) = (G_\text{low} + 10\,G_\text{mid} + G_\text{high})/12$; at $\mu = 0$ black does, and $G(0)$
is the same. All gains at 1 give $G = 1$. The compatibility build samples the curve on a table of
1024 entries instead, which shifts it by up to one entry
([ScreenKeyer-compat.md, section 1.5](ScreenKeyer-compat.md#15-the-tuning-curves-table)).

## 3. Screen matte processing

The key gives the matte; this section shapes it. The matte that enters the processing,
$\alpha_\text{in}$, is the $\alpha$ of section 1.4 without a pre-blur, and the matte of the blurred
source of section 8 with one. It goes through five stages, in this order; each is skipped at its
default. The spatial sizes (these stages' and the pre-blur's of section 8) are numbers of pixels at
full resolution: a size $s$ acts as $`s\,\lambda`$ pixels along both axes, where $\lambda$ is the
render scale (function [`sizeScale`](ScreenKeyer.cpp#L2111-L2121)), whatever the pixel aspect ratio
of the Source or of the project, as in openfx-misc's CImg filters. The operators stay isotropic,
with one radius. The compatibility build multiplies the sizes by the Source's pixel aspect ratio as
well, along both axes ([ScreenKeyer-compat.md, section
1.4](ScreenKeyer-compat.md#14-the-spatial-sizes-on-non-square-pixels)), and under spatial
processing it truncates the matte to 16 bits before the processing and again after it ([section
1.6](ScreenKeyer-compat.md#16-sixteen-bit-mattes-and-masks)).

The processing is *spatial* when a Clip Rollback, a despot or a softness is above 0 or a Screen
Dilate is not 0. A Clip Rollback above 0 counts with or without a clip, although without one it
changes nothing. The crop fill of section 7, the pre-blur's matte of section 8 and the NaN rules of
section 9 depend on whether the processing is spatial.

1. **Clip Black and Clip White** ($c_\text{lo}$, $c_\text{hi}$) stretch the matte linearly:
   $\alpha_c = \mathrm{clamp}((\alpha_\text{in} - c_\text{lo})/(c_\text{hi} - c_\text{lo}), 0, 1)$,
   and 0 where the two levels are equal (Clip Black above Clip White inverts the matte).
2. **Clip Rollback** $r$ restores the edges that the clip removed (formula below).
3. **Screen Despot Black** closes the matte (a dilation, then an erosion, by its size), and **Screen
   Despot White** opens it (an erosion, then a dilation).
4. **Screen Dilate** grows (positive) or shrinks (negative) the matte.
5. **Screen Softness** blurs it.

### 3.1 The grow operator

Dilation, erosion, the despots and the rollback share one sub-pixel operator,
$\mathrm{grow}(\alpha, r)$, function [`grow`](ScreenKeyer.cpp#L1328-L1477), with its kernel built by
[`growKernel`](ScreenKeyer.cpp#L1220-L1301). A neighbour at offset $j$ has the weight
$w_j = \mathrm{clamp}(|r| + 1 - \lVert j \rVert, 0, 1)$: full weight inside the radius, a linear
fall-off over the next pixel; the centre has the weight 1. The value $v$ of a pixel is a chain of
lerps that starts at 0 and visits the offsets one at a time, each reading the unprocessed matte:

```math
v \leftarrow 0, \qquad v \leftarrow \max\bigl(v,\; v + w_j\,(\alpha_j - v)\bigr) \quad \text{for each offset } j \text{ in turn.}
```

The offsets come in raster order, $\Delta y$ then $\Delta x$ ascending (row 0 at the bottom), except
that from $|r| = \sqrt 2$ up the offsets of a core rectangle $|\Delta y| \le h_y$, $|\Delta x| \le h_x$
come first, with

```math
h_y = \lfloor |r| / \sqrt{2} \rfloor, \qquad h_x = \Bigl\lfloor \sqrt{r^2 - h_y^2} \Bigr\rfloor,
```

the widest rectangle of offsets whose corner lies within $|r|$, all of weight 1: 1 by 1 (in
half-sizes) from $\sqrt 2$ to 2, 1 by 2 at 2.5, 2 by 2 at 3 and 3.5, 2 by 3 at 4. The order within the core
does not matter, since every weight there is 1. Neighbours outside the image are skipped, and so is
an offset whose left ($\Delta x - 1$) or lower ($\Delta y - 1$) kernel neighbour lies in the image,
has a larger weight and a matte value at least $\alpha_j$: that neighbour already counted the same
edge. A negative $r$ is the same operator on $1 - \alpha$.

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
image is split between tiles or threads. Four shortcuts give the same values up to the rounding of
the last lerp:

- where the matte is uniform over the kernel's square, the result is that value: the centre, of
  weight 1, sets it and no later lerp moves it;
- where $|r|$ reaches across the whole image (at least its diagonal), every weight is 1 and the
  result is the image's maximum;
- the offsets of the core rectangle, of weight 1, are never skipped, so their part of the chain is
  the maximum of the matte over them, which one sliding maximum per row of the core gives (function
  [`slidingExtremum`](ScreenKeyer.cpp#L1109-L1141));
- once $v$ reaches the largest value of the kernel's square, no later lerp can move it, so the chain
  stops there.

A kernel window of more than about four million offsets (a size of about 1000 pixels that does not
cover the image) is refused with an error message instead of a render.

### 3.2 Rollback

With $\beta(v) = \mathrm{clamp}((v - c_\text{lo})/(1 - c_\text{lo}), 0, 1)$ the black clip alone
(at $c_\text{lo} = 1$, $\beta(\alpha_\text{in})$ is the step $\alpha_\text{in} \ge 1$, and $\beta$
leaves the clipped matte unchanged), and $\alpha_e = \mathrm{grow}(\alpha_c, -r)$ the clipped matte
eroded by $r$,

```math
\alpha_r = \min\Bigl(\mathrm{grow}\bigl(\max(\beta(\alpha_\text{in}),\, \beta(\alpha_e)),\, r\bigr),\;
\max(\alpha_e,\, \alpha_\text{in})\Bigr).
```

The eroded clipped matte keeps the core of the clip, and around it the unclipped matte comes back.
Both are capped by a dilation by $r$ of the larger of the black-clipped matte and the eroded clipped
matte clipped at Clip Black again: the unclipped matte returns within $r$ of what Clip Black keeps,
and the clipped values hold where the clip's core reaches. With the grow of section 3.1 at an
integer size on a matte that is constant along one axis, the dilation of a maximum is the maximum of
the dilations, and the cap is the larger of the dilated black-clipped matte and the twice-clipped
matte opened by $r$ (eroded, then dilated); at other sizes the single dilation of the maximum
matters, as its fractional weights mix the two. Without a clip there is nothing to roll back.

The formula is the same at every size, so the rollback is continuous in its size and treats both
sides of an edge alike. The code is the function [`processMatte`](ScreenKeyer.cpp#L1735-L1840),
which runs all the stages of this section in order.

### 3.3 Softness

Screen Softness $s$ is three passes of a box of radius $\rho = s/3$ along each axis. The box of real
radius $\rho$ has the weight 1 on $|i| \le \lfloor \rho \rfloor$ and $\rho - \lfloor \rho \rfloor$
on the next pixel, normalised to a sum of 1; outside the image, the matte repeats its edge
(functions [`boxPass`](ScreenKeyer.cpp#L1488-L1528) and [`blurPlane`](ScreenKeyer.cpp#L1544-L1635)).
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
The passes along $y$ run first, then those along $x$: the box passes along the two axes commute, so
this is the same blur up to rounding. Each pass uses a running sum, or a direct sum when the line
holds a value that is infinite or above $2^{20}$ in magnitude (a running sum would keep a residue of
such a value); there, opposite infinities in one window give 0. A blur that would need a margin of
more than about four million pixels along an axis is refused with an error message instead of a
render.

## 4. Replace colours

The processing of section 3 and the pre-blur of section 8 change the matte; the replace colours
change the colour to follow. The replace is applied once, over the whole processing, between two
mattes: $a$, the matte $\alpha$ of section 1.4, of the unblurred source (a NaN reads as 1 there
under spatial processing, section 9), and $a' = \alpha_s$, the processed matte that section 3 gives.
Where the processing raises the matte, $`a' \gt a`$, by $\Delta = a' - a$, colour is added to the
despilled colour $C$ (which starts as $D$); where it lowers it, $C$ is scaled by $a'/a$ (0 where
$a = 0$). With $R$ the replace colour and a bar for the mean of the three channels:

| Method | $`\Delta \gt 0`$ |
|---|---|
| None | $C$ (and no scaling where the matte is lowered) |
| Source | $`C + \Delta\,(X - D)/(1 - a)`$ where $`a \lt 1`$: the removed spill, in proportion |
| Hard Colour | $`C + \Delta\,R`$ |
| Soft Colour | $`C + \Delta\,\hat R\,\bar s`$, with $\hat R = R/\bar R$, or $(1, 1, 1)$ when $\bar R = 0$ |

Soft Colour gives the replace colour the brightness $\bar s$ of the spill that the despill removed,
the mean $\overline{X - D}$ over the three channels. Where the despill key $k_d$ is at most 1, it
takes its magnitude, $\bar s = |\overline{X - D}|$, so that a pixel darker than the screen colour,
whose despill clips some channels at 0, still gets colour back; above 1 it takes the signed mean,
$\bar s = \overline{X - D}$. The same rule holds for the inside replace. After the replace, the
screen matte is legalised once more, $\alpha_1 = \mathrm{clamp}(\max(\alpha_s, \max_i C_i), 0, 1)$
(function [`replaceColour`](ScreenKeyer.cpp#L1903-L1959), called once per pixel from
[`render`](ScreenKeyer.cpp#L2458-L2466)).

## 5. Masks and source alpha

The inside mask $m_i$ is the InM input's luminance (the mean of R, G and B), inverted luminance,
alpha or inverted alpha, clamped to $[0, 1]$, and 0 where the component is NaN. Outside the input's
region of definition the input is transparent black, as an OFX image is there, so its luminance and
its alpha are 0 and the inverted components 1: an inverted mask smaller than the source makes the
pixels around it opaque. An image without an alpha channel has an alpha of 1, and an alpha-only
image a luminance of 0. The mask blends the result towards the opaque pixel that the Inside Replace
method makes from the despill key alone, $a_0 = \mathrm{clamp}(1 - k_d, 0, 1)$:

```math
C_\text{in} = \mathrm{replace}(D, X;\; a_0 \to 1), \qquad
C_2 = (1 - m_i)\,C + m_i\,C_\text{in}, \qquad \alpha_2 = \alpha'_s + m_i\,(1 - \alpha'_s), \quad
\alpha'_s = \mathrm{clamp}(\alpha_s, 0, 1).
```

The mask adds to the processed matte $\alpha_s$ (the clipped $\alpha_\text{in}$ when no spatial
stage is set), not to the Screen Matte view's $\alpha_1 = \max(\alpha_s, \max_i C_i)$: the despilled
colour raises the alpha only in the final matte below. The two differ where the despilled colour is
above the clipped matte, which a Clip Black makes common.

The outside mask $m_o$ (OutM, the same rules) then removes colour and matte,
$`C_3 = (1 - m_o)\,C_2`$ and $`\alpha_3 = (1 - m_o)\,\alpha_2`$, so it wins where both masks are
set. Source Alpha $a_s$ is ignored by default. Both of its other methods clamp it first,
$\hat a_s = \mathrm{clamp}(a_s, 0, 1)$, so that the masks and the result stay within $[0, 1]$: Add
To Inside Mask replaces $m_i$ by the union $m_i + \hat a_s(1 - m_i)$ (by $\hat a_s$ without InM),
and a NaN or infinite $a_s$ adds nothing to the inside mask, as Normal ignores it; Normal multiplies
$C_3$ and $\alpha_3$ by $\hat a_s$, or by 1 where $a_s$ is NaN or infinite. The final matte is
raised a last time to the colour, capped at 1: $\alpha_f = \max(\alpha_3, \min(\max_i C_{3,i}, 1))$,
a clamp of $\max(\alpha_3, \max_i C_{3,i})$ since $\alpha_3$ is within $[0, 1]$. The code of this
section and the next is in the function [`render`](ScreenKeyer.cpp#L2175-L2581).

The compatibility build uses the source alpha as it is with Add To Inside Mask, so that a source
alpha above 1 extrapolates the colour and raises the alpha above 1, and a negative sum gives no
inside mask ([ScreenKeyer-compat.md, section
1.8](ScreenKeyer-compat.md#18-add-to-inside-mask-with-a-source-alpha-out-of-range)), and clamps it at
1 only with Normal, so that a negative source alpha makes the colour and the alpha negative
([section 1.9](ScreenKeyer-compat.md#19-source-alpha-normal-with-a-negative-source-alpha)); there,
$\alpha_3$ leaves $[0, 1]$ through the source alpha, and $\alpha_f$ keeps it. It also truncates the
inside mask to a multiple of $1/65535$ and floors the outside mask to a multiple of $2^{-16}$
([section 1.6](ScreenKeyer-compat.md#16-sixteen-bit-mattes-and-masks)).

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

The output's region of definition is the Source's, and without a Source the output is transparent
black. The Bg input, like the masks, is transparent black outside its own region of definition. The
output is premultiplied in the Final Result view (unpremultiplied with Unpremultiply Result) and in
the Composite view, unpremultiplied in the Intermediate Result view, opaque in the Source Alpha,
matte, mask and Status views, and as premultiplied as the Source in the Source view.

Status starts from black where $\alpha_f \le \varepsilon = 2^{-15}$, white where
$\alpha_f \ge 1 - \varepsilon$ and grey elsewhere, then blends towards green by the raise of the
screen matte processing $\alpha_s - a$ ($a$ of section 4, so the pre-blur's raise counts), towards
blue by $m_i(1 - a_0)$, and towards dark red $(0.25, 0, 0)$ by $m_o$ where $`\alpha_2 \gt 0`$ and,
with Source Alpha Normal, by $1 - \hat a_s$ (0 where $a_s$ is NaN or infinite) where the matte
before it is positive. Each amount is clamped to $[0, 1]$, except the blue one, which is within
$[0, 1]$ already and only skipped where it is not positive (in the compatibility build, the inside
mask can be above 1 with Add To Inside Mask, and the blue blend then extrapolates).

Unpremultiply Result applies to the Final Result view only. It divides every pixel with
$|\alpha_f| \ge 2^{-24}$, however small (in the compatibility build, a negative alpha from Source
Alpha Normal included), and leaves the colour 0 below it: $2^{-24}$ is the spacing of
single-precision values just below 1, so a smaller $\alpha_f$ is a rounding residue of the key (on a
pixel within a rounding of the screen colour, for example) rather than a coverage, and dividing by
it would blow the residue up into a colour.

With Add To Inside Mask, the compatibility build's Inside Mask view shows instead the raw mask plus
the source alpha in all four channels, or plus the Edge Colour where a Colour crop fills the source
([ScreenKeyer-compat.md, section
1.2](ScreenKeyer-compat.md#12-the-inside-mask-view-with-add-to-inside-mask)).

The Source, Source Alpha, Inside Mask and Outside Mask views don't compute the matte: a size that
the screen matte processing refuses (sections 3.1 and 3.3) fails only in the other views.

## 7. Source crops

Left, Right, Bottom and Top are fractions of the source's width and height. Along an axis of $n$
pixels, with lo and hi the smaller and the larger of the two bounds, the kept pixels are
$`\lfloor \text{lo}\,n \rfloor \le i \lt \lfloor \text{hi}\,n \rfloor`$; equal bounds, or an empty
span, do not crop that axis. Outside them, X Method and Y Method give the Edge Colour (alpha
included), the nearest kept pixel (Repeat), the mirror image with the edge pixel repeated (Reflect),
or the kept span repeated periodically (Wrap). A pixel outside on an axis whose method is Colour
takes the Edge Colour (function [`cropSource`](ScreenKeyer.cpp#L807-L829)).

With a crop, the spatial operators of section 3 run on the kept rectangle as on an image of its own,
so that they see the kept pixels only, with the edges of the rectangle as image edges. The crop
methods then map the processed matte outside the rectangle, as they map the source. The pixels that
the Colour method fills are not processed: their screen matte is the key of the Edge Colour's red,
green and blue (section 1, unblurred), clipped by Clip Black and Clip White, the value that they
have with every spatial size at 0 (function [`cropProcessMatte`](ScreenKeyer.cpp#L1848-L1896)). So
the fill does not depend on the spatial sizes, and an Edge Colour equal to the Screen Colour keys
away. The replace colours there see only the change that the clip makes, and the Edge Colour's alpha
is their source alpha (section 5). Under spatial processing, the compatibility build gives those
pixels the mean of the Edge Colour's red, green and blue as their processed matte instead
([ScreenKeyer-compat.md, section
1.1](ScreenKeyer-compat.md#11-the-colour-crops-fill-under-spatial-processing)). The compatibility build also
repeats the kept rectangle's edges at each grow of section 3, where the default build skips the
pixels outside it as at the image's edges ([ScreenKeyer-compat.md, section
1.10](ScreenKeyer-compat.md#110-the-grows-at-a-crops-edges)).

## 8. Pre-blur

Screen PreBlur changes only the matte: the source is blurred with the kernel of section 3.3 (black
outside the image, and with no limit on $\rho$ but the margin of section 3.3), and the matte that
enters section 3 is made from the blurred source $\tilde X$. Without spatial processing (no
rollback, despot, dilate or softness: section 3), it is the key of the blurred source legalised with
the despilled colour of the unblurred one,
$\mathrm{clamp}(\max(1 - k(\tilde X), \max_i D_i), 0, 1)$, so that a pre-blur alone never makes an
opaque foreground pixel transparent. With spatial processing, it is the whole matte of the blurred
source, $\mathrm{clamp}(\max(1 - k(\tilde X), \max_i \tilde D_i), 0, 1)$, which the operators then
shape. The despill, the replace colours and the masks use the unblurred source in both cases, so
grain is smoothed out of the matte without softening the colour. The pre-blur's change of the matte
also goes through the Screen Replace: section 4 compares the processed matte with the matte of the
unblurred source. The code is in the function [`render`](ScreenKeyer.cpp#L2277-L2314).

With a crop, the pre-blur runs on the cropped source over the whole image, with or without spatial
processing, so the kept pixels near the crop's edge see the pixels that the crop method puts outside
it (the Edge Colour, or the repeated, reflected or wrapped pixels). Outside the kept rectangle, the
crop methods then map the matte as they map the source: the pixels that a Colour method fills key
from the unblurred Edge Colour, and a pixel outside on a Repeat, Reflect or Wrap axis takes the
matte of the kept pixel that the crop method maps it to (the nearest one for Repeat). Without
spatial processing, this maps the blurred matte; with it, section 7 processes the blurred matte on
the kept rectangle and maps the processed one.

## 9. Edge cases

A biased screen colour $\beta S_g$ whose channels are exactly equal, a grey or black screen without
bias included, has no saturation: ScreenKeyer then keys nothing, and the result is the source with
an alpha of 1 ($(0.5, 0.5, 0.5 + 10^{-7})$ already keys). A screen colour that is not grey is keyed
by its saturation $\mathrm{sat}(\beta S_g)$ as the key computes it, from the screen colour rounded
to single precision (section 1.2), for the alpha key and for the despill key alike. Where that
saturation is 0 or below at the chosen balance (such as (0.1, 0.7, 0.7) at a balance of 1, exactly
0), there is nothing to compare, and no pixel is keyed; at an exact 0, the compatibility build keys
the pixels of negative saturation to transparent black instead ([ScreenKeyer-compat.md, section
1.3](ScreenKeyer-compat.md#13-a-screen-colour-without-saturation)). Where it is a tiny positive
residue, the key is the ratio to that residue: each pixel is then kept or keyed to transparent
black by the sign of its own saturation. Negative screen components follow the equations. A Screen
Gain of 0 or below keys as $10^{-4}$, and a zero bias channel drops that channel from the key.
Clip Black equal to Clip White gives a matte of 0.

A NaN in the source gives a NaN key: that channel and the matte stay NaN, the other channels pass
through, and Status is grey. With a pre-blur and no other spatial stage, the matte is that of the
blurred source, which counts the NaN channel as 0, raised to the despilled colour without its NaN
channel, so it is finite there. Every maximum of a matte and colour channels (the legalised mattes
of sections 1.4 and 4, the final alpha of section 5) raises the matte $m$ to each channel in turn,
$`C_i \gt m`$ ? $C_i$ : $m$ (function [`chainMax`](ScreenKeyer.cpp#L371-L380)), so a NaN channel
drops out and a NaN matte stays NaN. Under spatial processing (a rollback, a despot, a dilate or a
softness), a NaN matte counts as 1, an opaque pixel, both in the operators and in the matte that the
replace colours start from: it does not spread to its neighbours, the processed matte, the Screen
Matte view and the final alpha there are finite, and the colour keeps NaN only in the source's NaN
channels. The pre-blur and the softness count a NaN channel as 0, and opposite infinities within one
blur window give 0 there, so neither spreads a NaN. An infinite primary channel keys the pixel to
transparent black, with two exceptions: the channels where $S_g$ is 0 keep their value (section
1.4), and with the tuning on and a gain of at most 1 at the top level of the curve, the tuned
saturation of section 2 is $\infty - \infty$ and the key is NaN, as for a NaN channel. An infinite
other channel gives a key of 0, or NaN, as for a NaN channel, where that channel's weight is 0 (a
balance of 0 for $h$ or 1 for $\ell$, or a zero bias channel). NaN in a mask counts as 0.

The NaN and out-of-range values above are those of a floating-point output. An 8-bit or 16-bit
output is clamped to $[0, 1]$ and rounded to the nearest level, and a NaN gives 0 there.

## 10. Known limitations

The grow operator of section 3.1 is not monotone on grey mattes, because of its skip: raising a
neighbour can lower the result (section 3.1 gives an example), and the despots and the rollback
inherit that. The matte processing is not reversible either: a despot of the opposite polarity
(Despot Black on an isolated white pixel) changes the spot instead of keeping it.

Near the matte's edges, the grow costs about $`\sqrt{2}\,|r|`$ steps per pixel for the core
rectangle (one sliding maximum per row of the core, each of a constant cost per pixel), plus the
ordered chain over the offsets outside the core rectangle, where the chain does not stop early.
Those offsets number about $`(\pi - 2)\,r^2`$ of weight 1 plus a ring of about $`2\pi|r|`$ of
fractional weight: 22 at a size of 2.5, 148 at 10 and 3120 at 50. The uniform areas take the
shortcut of section 3.1, and the despots and the rollback run the grow twice, so large sizes on
large images are still slow. A host that renders in tiles repeats, for each tile, the processing of
the tile's surroundings within the reach of the sizes; with a crop and any spatial stage or
pre-blur, each render processes the whole image.

## Appendix: the parameters

The parameters, in the order of the panel, with their script names, defaults and ranges. No
parameter enables, disables or hides another: the Despill Bias, for example, stays editable while it
is ganged with the Alpha Bias, and then has no effect. A size is a distance in pixels at full
resolution (section 3). Its slider spans 0 to 50 (-50 to 50 for Screen Dilate), or 0.028 of the
source format's width (the project's, on hosts that don't give the source format) on the hosts that
let a plug-in change a slider's range (the project's width on every host in the compatibility
build: [ScreenKeyer-compat.md, section 1.7](ScreenKeyer-compat.md#17-the-range-of-the-size-sliders)),
and any value above it is used. On a host that does not
enforce the ranges, a negative size other than Screen Dilate acts as 0, and so does a negative
tuning gain, and the Screen Balance, the clip levels, Mid Tones At and the crop bounds are clamped
to $[0, 1]$.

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

<a id="cite-history"></a>The colour-difference process comes from film: Petro Vlahos's blue-screen
process replaced the blue record of the foreground by a synthetic one, made from the green record
and a colour-difference mask [[1]](#ref-1). His later electronic version [[2]](#ref-2) gates the
background by how much the blue exceeds the green; Smith and Blinn take the formula of its claims as
the first of the Vlahos forms that they analyse, in the Previous Work section of their paper
[[3]](#ref-3). ScreenKeyer applies the same colour difference to digital images, with one ratio that
gives both the matte and the despill; its equations and operators are openfx-misc's own.

## References

<a id="ref-1"></a>[1] P. Vlahos, "Composite color photography", US patent 3,158,477, filed 2 April
1959, granted 24 November 1964,
[patents.google.com/patent/US3158477A](https://patents.google.com/patent/US3158477A/en). Cited in
the [Introduction](#cite-intro) and the [History](#cite-history).

<a id="ref-2"></a>[2] P. Vlahos, "Electronic composite photography", US patent 3,595,987, filed 20
February 1969, granted 27 July 1971,
[patents.google.com/patent/US3595987A](https://patents.google.com/patent/US3595987A/en). Cited in
the [Introduction](#cite-intro) and the [History](#cite-history).

<a id="ref-3"></a>[3] A. R. Smith and J. F. Blinn, "Blue screen matting", Proceedings of the 23rd
Annual Conference on Computer Graphics and Interactive Techniques (SIGGRAPH 96), ACM, pp. 259-268,
August 1996, [doi:10.1145/237170.237263](https://doi.org/10.1145/237170.237263). Cited in the
[Introduction](#cite-intro) and the [History](#cite-history).
