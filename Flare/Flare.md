# Flare: how a lens flare element is drawn

**TL;DR.** Flare adds one lens flare element, or several random copies of it, to the RGB channels of its
input. An element is a radial profile (a disc, a ring, or both) that is evaluated at a distance which the
polygon, anamorphic and chromatic parameters warp, then darkened around its circumference by the asymmetry,
and scaled by a visibility that fades the flare as its light leaves the frame.

## Summary

Every element has a center on the line from the light (Position) to the center of the project. Around that
center, three radii define a profile: Inner Color inside the inner radius, a raised-cosine blend to Ring Color
at the middle radius, and a raised-cosine fade to black at the outer radius. Before the profile is read, the
distance of each pixel from the center is stretched horizontally by Anamorph, scaled per channel by Chroma
Spread, offset per channel by Chroma Shift, and multiplied by the polygon factor of Edge Flattening, which turns
the circle into a polygon with rounded corners. The value read from the profile is multiplied by the asymmetry
factor of the pixel's angle, by Brightness, and by the visibility of the light, which depends on where the
light is relative to the frame and on an optional mask channel around it. With Repeat above 1, each copy of the
element draws its offset, size, hue, brightness, visibility, flattening and rotation at random from its own
seed.

## Introduction

The sections below follow the order in which a pixel is computed: the [geometry](#geometry) of an element (its
center and the warped distance), the [radial profile](#the-radial-profile), the [polygon](#the-polygon), the
[asymmetry](#the-asymmetry), the [visibility](#the-visibility), and the [random copies](#several-flares).
Distances are in canonical coordinates (pixels at full resolution, x times the pixel aspect ratio) unless
stated otherwise. The code is in `Flare.cpp`: `flareValue()` evaluates one element at one point, and
`FlarePlugin::getElements()` builds the elements of a frame.

```mermaid
flowchart LR
    P[pixel] --> D[distance to the center<br/>anamorph, chroma shift]
    D --> F[polygon factor]
    F --> R[radial profile<br/>per channel]
    R --> A[asymmetry]
    A --> V[brightness and visibility]
    V --> O[added to the input RGB]
```

## Geometry

Let $L$ be the light (Position) and $C$ the center of the project. The center of the element is
$c = L + o\,(C - L)$, where $o$ is Offset: 0 puts the element on the light, 1 on the center of the project, and
negative values put it beyond the light, as the ghosts of a real lens do.

For a pixel at $p$ and a channel $k$ (red, green or blue), the offset from the center is
$\delta = p - c - s_k\,\sigma\,(\cos\alpha, \sin\alpha)$, where $\sigma$ is Chroma Shift, $\alpha$ its angle,
and $s_k$ is $+1$ for red, $0$ for green and $-1$ for blue. Anamorph $a$ stretches the element along x and
shrinks it along y by the same factor, so that its area is kept: the distance is
$d = \sqrt{(\delta_x/a)^2 + (a\,\delta_y)^2}$. At $a = 0$, no element is drawn: it is the limit of an
element squeezed to no width as $a$ goes to 0; a negative $a$ is its absolute value, as for Size Mult. Each "Rel" checkbox adds the
direction from the light to the center of the project, $\operatorname{atan2}(C - L)$, to its angle, so that the
element turns with the light as it moves.

## The radial profile

Each channel has its own radii, the three Radius values times the absolute value of Size Mult, times $1 + \kappa$
for red and $1/(1 + \kappa)$ for blue, where $\kappa$ is Chroma Spread. As $\kappa$ goes down to $-1$, red shrinks
to nothing and blue grows without bound; below $-1$, red stays empty and blue stays infinite, its center value
everywhere. With radii $r_1 < r_2 < r_3$, Inner Color $i$, Ring
Color $g$, and the falloffs $f_\text{in}$ and $f_\text{out}$ of the channel, the profile is

$$
v(d) = \begin{cases}
i & d < r_1,\\
i + (g - i)\,\phi\!\left(\frac{r_2 - d}{r_2 - r_1}, f_\text{in}\right) & r_1 \le d < r_2,\\
g\,\phi\!\left(\frac{d - r_2}{r_3 - r_2}, f_\text{out}\right) & r_2 \le d < r_3,\\
0 & d \ge r_3,
\end{cases}
\qquad
\phi(w, f) = \frac{1 + \cos\!\big(\pi\,(1 - (1 - w)^f)\big)}{2}.
$$

$\phi$ is a raised cosine from 1 at $w = 0$ to 0 at $w = 1$; a falloff above 1 makes it fall sooner. At a falloff
of 0, $\phi$ is 1 up to $w = 1$: the ring keeps its color up to the radius where it ends. Below 0, $(1 - w)^f$ grows
without bound towards $w = 1$, and $\phi$ oscillates faster and faster; where the power overflows, $\phi$ is $1/2$,
the mean of the oscillation. With an
inner radius of 0 and a middle radius of 0, the element is a glow that fades from Ring Color at its center.

## The polygon

Edge Flattening $e$ multiplies the distance by $1 + e\,(P(\theta) - 1)$, where $\theta$ is the angle of the
pixel from the first corner (Corners Angle) and $P$ is the inverse of the radius, along $\theta$, of a polygon
of $n$ corners (Corners; fewer than 3 keeps the circle). The polygon has its corners on
the unit circle and its edges at $h = \cos(\pi/n)$ from the center. Each corner is rounded by an arc of radius
$\rho$ tangent to both of its edges, so that $P = \cos\beta / h$ along the straight part of an edge ($\beta$ the
angle from the edge's normal), and $P = 1/b$ on the arc, where $b$ is the distance from the center to the arc
along $\theta$. Corner Sharpness sets $\rho = h\,r(s)$: $r(0) = 1$ is the inscribed circle (a circle of radius
$h$, so that a sharpness of 0 only shrinks the element), $r$ decreases to 0.0183 at a sharpness of 1 and to 0 at
2, the sharp polygon. Between those values, $r$ is interpolated linearly in a table measured on renders of five
corners (`flareRoundness()`).

## The asymmetry

With Repeat $m$, Multiplier $\mu$, Falloff $f$ and Angle $\gamma$, the value is
multiplied by $\mu + (1 - \mu)\,\phi(w, f)$ with $w = |\operatorname{wrap}(m(\theta - \gamma))|/\pi$, where
$\operatorname{wrap}$ brings an angle into $[-\pi, \pi]$: the element is at full brightness along $\gamma$ and
the $m - 1$ other directions evenly spaced from it, and at $\mu$ times its brightness halfway between them.

## The visibility

The element is multiplied by Brightness and by a visibility that has two factors. The first one fades the
flare as the light leaves the frame: with $u$ the distance from the light to the center of the frame divided by
the half diagonal of the frame (both in pixels, so that the corners of the frame are at $u = 1$), it is 0 from
Out on, else 1 up to In (Out comes first: with Out at In or below, the flare is invisible from Out on), and the
raised cosine $\frac{1}{2}(1 + \cos(\pi\,\frac{u - \text{In}}{\text{Out} -
\text{In}}))$ in between. The second one is optional: the mean of a channel of the input (Mask) around the
light, weighted by $(1 - t^2)^2$ along x and along y, where $t$ is the distance relative to Mask Blur. A matte
of an object that passes in front of the light thus dims the flare smoothly.

## Several flares

With Repeat above 1, every element draws, for each of the seven random parameters, a number $u_j$ in $[-1, 1]$
from a hash of the element's index, of its own seed and of Seed. Its offset becomes $o + \text{Random
Offset}\,u_1$, its size is multiplied by $1 + \text{Size}\,u_2$, its colors turn around the grey axis by
$2\pi\,\text{Hue}\,u_3$, its brightness is multiplied by $1 + \text{Brightness}\,u_4$, it is hidden with the
probability Visibility, its Edge Flattening becomes $e + \text{Edge Flattening}\,u_6$, and its corners turn by
$2\pi\,\text{Rotation}\,u_7$. The same seeds always give the same flares.

The presets set the values of a few typical elements: a series of small pentagonal ghosts (MultiPenta), a large
faint rainbow ring (LgRainbow), and bright glows (Bright, ManyBright, Symmetry4). Reset All puts every
parameter back to its default, with a Random Offset of 0.
