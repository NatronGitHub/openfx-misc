# ScreenKeyer: compatibility with Keylight

## TL;DR

ScreenKeyer's parameters, views and equations follow those of Keylight, a commercial
colour-difference keyer, and its tests compare the two renders pixel by pixel. Ten behaviours of
Keylight's renders look like defects and have a rule that is known, so the default build of
ScreenKeyer does what a user can expect instead, and a build with the preprocessor macro
`SCREENKEYER_KL_COMPAT` reproduces them. This document lists them, then the measured behaviours
that both builds follow as features, then the differences that neither build reproduces, each with
the test that shows it.

## Summary

[ScreenKeyer: the algorithm](ScreenKeyer.md) describes what ScreenKeyer computes, stage by stage.
That design was built from black-box renders of Keylight: the same inputs and parameter values given
to both keyers, the outputs compared pixel by pixel, and the equations fitted until the residuals
fell below the tests' tolerance. Keylight's renders were made with one render thread, because its
renders with several threads change from one render to the next (section 3). Every statement below
about Keylight is a statement about those renders: "the renders match …" means that a model with
that rule reproduces them, not that Keylight is known to compute it that way.

Ten behaviours of those renders break a property that a user can expect, so only the compatibility
build reproduces them: a Colour crop's fill whose matte jumps as soon as a spatial size leaves 0, an
Inside Mask view that shows a sum out of $[0, 1]$ instead of the mask that the matte uses, a screen
colour without saturation that keys some pixels anyway, spatial sizes multiplied by the pixel
aspect ratio, a tuning curve shifted from its levels by the table that samples it, an inside mask
that a source alpha outside $[0, 1]$ takes out of $[0, 1]$, a negative source alpha that makes the
result negative, mattes and masks kept at 16 bits, size sliders fitted to the project's width
rather than the source's, and grows that repeat a crop's edges where they skip the image's. Both
builds follow the other measured behaviours, which are features of the method, and neither
reproduces a few differences whose rule is not known: rounding residues, renders that change with
the number of threads, the grow on a few pixels of grey mattes, and defects at the edges of the
image or of the inputs' range.

## Introduction

A plug-in that imitates another keyer has to decide, for each behaviour of the other keyer's
renders, whether it is a feature that users rely on or an accident of its implementation. The rule
that ScreenKeyer follows is to match the features (the parameters, their defaults and ranges, and
the visible result of every stage), and, where a measured behaviour is an accident whose rule is
known, to do what a user can expect in the default build and to reproduce the accident in the
compatibility build, for users who need renders closer to Keylight's. A user can expect continuity
in a parameter, a view or an input that means what its name says (a mask view shows the mask, a
screen colour with nothing to compare keys nothing, a mask and a coverage stay within $[0, 1]$), a
size that does not depend on how the pixels are shaped, a gain curve placed at the levels that
Mid Tones At sets, floating-point mattes, and a slider that fits the image. The ten exceptions are
the behaviours of section 1.

The tests live in two places of the openfx-misc repository. The pixel comparisons with Keylight are
the cases of [tests/nuke/cases/ScreenKeyer.py](../tests/nuke/cases/ScreenKeyer.py), named below by
their case name; each case renders Keylight single-threaded and ScreenKeyer through the OFX test
host hostDemo, and compares the pixels with a tolerance of $10^{-4}$. A difference that is known is
a strict expected failure, paired with a passing *twin* that bounds it (how many pixels may differ,
and by how much at most), so that the difference is accepted and a regression still fails. The
renders that check ScreenKeyer alone, against values computed by hand, are those of
[.github/tools/rendertest.d/ScreenKeyer.sh](../.github/tools/rendertest.d/ScreenKeyer.sh). Links
named "section N" go to [ScreenKeyer: the algorithm](ScreenKeyer.md); a plain "(section N)" is a
section of this document.

Section 1 lists the ten behaviours that only the compatibility build reproduces: the matte of the
pixels that a Colour crop fills under spatial processing, the Inside Mask view with Add To Inside
Mask, the key of a screen colour with no saturation, the spatial sizes on non-square pixels, the
table of the tuning curve, Add To Inside Mask and Normal with a source alpha outside $[0, 1]$, the
16-bit mattes and masks, the range of the size sliders, and the grows at a crop's edges. Section 2
lists the measured behaviours that both builds follow as features of the method. Section 3 lists the
differences that no build reproduces, because their rule is not known or they are rounding: values
that Keylight's renders round, renders that change with the number of threads, the grow on a few
pixels of grey mattes, and defects at the edges of the image or of the inputs' range.

## 1. The compatibility build

`SCREENKEYER_KL_COMPAT` is not defined by default, and no build option or parameter defines it: it
is set by hand on the compiler's command line (`-DSCREENKEYER_KL_COMPAT`). The parameters, their
labels and their hints are the same in both builds, and describe the default build. The code of each
behaviour sits in an `#ifdef SCREENKEYER_KL_COMPAT` block of [ScreenKeyer.cpp](ScreenKeyer.cpp),
next to the default code, with a comment that says what the renders show and why the default
differs: the Colour crop's fill in [`cropProcessMatte`](ScreenKeyer.cpp#L1879-L1895), the Inside
Mask view in the function `render` ([its setup](ScreenKeyer.cpp#L2355-L2361) and [its pixel
loop](ScreenKeyer.cpp#L2411-L2438)), the screen colour without saturation in the method
`ScreenKey::key` ([the test of the screen's saturation](ScreenKeyer.cpp#L1018-L1038) and [the sign
rule](ScreenKeyer.cpp#L1043-L1047)), the sizes in [`sizeScale`](ScreenKeyer.cpp#L2114-L2120),
after [its comment](ScreenKeyer.cpp#L2100-L2110), the tuning table in the class `TuningCurve` ([its
table](ScreenKeyer.cpp#L885-L905) and [its reading](ScreenKeyer.cpp#L921-L928)), the 16-bit
mattes in [`processMatte`](ScreenKeyer.cpp#L1748-L1769) ([after the
processing](ScreenKeyer.cpp#L1834-L1838)) and the masks in the function `render`
([inside](ScreenKeyer.cpp#L2382-L2388) and [outside](ScreenKeyer.cpp#L2446-L2450)), the sliders'
range in [`updateSizeDisplayRanges`](ScreenKeyer.cpp#L2706-L2711), the source alpha in the
function `render` ([Add To Inside Mask](ScreenKeyer.cpp#L2390-L2407) and
[Normal](ScreenKeyer.cpp#L2484-L2494)), and the grows at a crop's edges in
[`growRepeatEdges`](ScreenKeyer.cpp#L1688-L1731), which [`cropProcessMatte`](ScreenKeyer.cpp#L1864-L1878)
turns on and [`processMatte`](ScreenKeyer.cpp#L1782-L1788) calls.

In the default build, the cases of this section are documented expected failures (their twins bound
the difference). The same suite has a mode for the compatibility build, set by the environment
variable `SCREENKEYER_KL_COMPAT`, with `PREFIX` an install of that build:

```sh
SCREENKEYER_KL_COMPAT=1 pytest tests/nuke --ofx-prefix PREFIX -k ScreenKeyer
```

hostDemo's clips have the pixel aspect ratio of its project, 16/15, which the compatibility build
multiplies its sizes by (section 1.4). So that the sizes compare like for like, that mode renders
Keylight at that aspect too in every case with a spatial size: both sides then work at 16/15 of the
case's sizes. The cases without a spatial size keep square pixels on Keylight's side, where Keylight
keeps the last column of its source (section 3).

In that mode, the cases of sections 1.1 to 1.3, 1.5, 1.6 and 1.8 to 1.10, and those of section 1.4
at the aspect of 16/15, match Keylight at the standard tolerance. The mode
cannot test the compatibility build at an aspect of 2, since hostDemo's clips keep the aspect of its
project, so the cases `ScreenKeyer PAR 2, …` repeat the checks at 16/15 there.

The other differences stay expected failures, with twins measured in that mode, all at 16/15 of
their cases' sizes. Those of sections 2 and 3 are measured at the scaled sizes, where `ScreenKeyer
dilate 2, random` (2.133) and the rollbacks with both clips, at the non-integer sizes that the
scaling gives, match, except the two cases on the grey runs of section 3: the erosion by 3.2 differs
on 2 pixels by up to 0.0304, and the rollback on 2 pixels by up to 0.0760, within the default
build's twins. The cases `ScreenKeyer pre-blur 3, inside mask` (3.2) and `ScreenKeyer pre-blur 3.2,
inside mask` (3.413) match an inside mask of 0 in Keylight's last column (section 3). The
`test_param_ranges.py` probes that set a spatial size to 0 or below have no spatial processing, so
they lose Keylight's last column too (one column, by up to 1).

### 1.1 The Colour crop's fill under spatial processing

Where the Colour method of a crop fills the source ([section 7](ScreenKeyer.md#7-source-crops)) and
any spatial stage is on (a rollback, a despot, a dilate or a softness), Keylight's renders give the
filled pixels a processed matte equal to the mean of the Edge Colour's red, green and blue, whatever
its key and its alpha: an Edge Colour of (0.1, 0.9, 0.2) gives 0.4 there, (0.8, 0.5, 0.1) and the
blue screen colour (0.2, 0.3, 0.9) give 7/15, and black gives 0. With no spatial stage, the same
pixels keep the Edge Colour's own key. So the fill jumps as soon as a spatial size leaves 0: an Edge
Colour equal to the screen colour keys to 0 at a Screen Softness of 0 and to 0.467 at $10^{-4}$.

The default build keeps the Edge Colour's own key, clipped, at every spatial size: the value of
every size at 0, so that the fill does not jump with the sizes, and the Edge Colour stays a fill
colour of the source, keyed like any other pixel. The compatibility build uses the mean of red,
green and blue.

Tests: the cases `ScreenKeyer crop Colour, Colour, softness 2`, `ScreenKeyer crop Colour, Repeat,
softness 3, opaque Edge Colour` and `ScreenKeyer crop Colour, Colour, rollback 1`; the renders
`ScreenKeyer Colour crop, screen colour, softness` and its three neighbours check the default
build's rule.

### 1.2 The Inside Mask view with Add To Inside Mask

With Source Alpha set to Add To Inside Mask, Keylight's Inside Mask view adds the source alpha to
all four channels of the raw inside mask, so that it shows values up to 2, its alpha included (every
other matte view has an alpha of 1); where a Colour crop fills the source, it adds the Edge Colour
channel by channel instead ((0.3, 0.6, 0.9, 0.5) with no inside mask shows (0.3, 0.6, 0.9, 1.5)).
The matte itself uses the union $m + a(1 - m)$ of the mask $m$ and the source alpha $a$, so an
inside mask of 0.5 and a source alpha of 0.5 show (1, 1, 1, 1.5) where the matte uses 0.75.

The default build shows the mask that the matte uses, as grey with an alpha of 1 ([section
6](ScreenKeyer.md#6-views)); the compatibility build shows the sum. The default is off because the
sum, out of $[0, 1]$, with colour and an alpha above 1, no longer shows the mask that the matte
uses, which is what a mask view is for.

Tests: the cases `ScreenKeyer view Inside Mask, Add To Inside Mask` and `ScreenKeyer view Inside
Mask, Add To Inside Mask, Colour crop`; the renders `ScreenKeyer view Inside Mask, Add To Inside
Mask` and `…, Colour crop` check the default build.

### 1.3 A screen colour without saturation

A screen colour that is not grey but whose weighted saturation is exactly 0 at the chosen balance,
such as (0.1, 0.7, 0.7) at a balance of 1, has no colour difference to compare with. Keylight's
renders then keep the pixels of positive saturation unchanged with an alpha of 1 and key the others
to transparent black: the renders match a key ratio of plus infinity for a negative saturation and
of 0 for a positive one.

At other gains, Keylight's renders of the same colour no longer follow that rule, while
ScreenKeyer's saturation of that colour stays exactly 0 at every gain, and where ScreenKeyer's own
saturation is a tiny rounding residue, the renders follow its sign in some cases only; section 3
gives the measurements.

The default build keys nothing at a saturation of 0 or below, as for a grey screen ([section
9](ScreenKeyer.md#9-edge-cases)): with nothing to compare, no pixel is keyed. The compatibility
build reproduces the sign rule for a saturation that is exactly 0 in ScreenKeyer's arithmetic, which
for (0.1, 0.7, 0.7) at balance 1 holds at every Screen Gain, while the renders keep the rule at a
gain of 1 only: at 1.5 the compatibility build keys the pixels that the renders keep (section 3).

Tests: the case `ScreenKeyer zero-saturation screen`; at other gains and for residues, the cases
`ScreenKeyer zero-saturation screen, gain 1.5`, `…, gain 0.5`, `…, gain 0.5, rgb`, `ScreenKeyer
saturation residue`, `ScreenKeyer larger saturation residue` and `ScreenKeyer negative saturation
residue` (section 3); the renders `ScreenKeyer zero-saturation screen, negative saturation` and `…,
positive saturation` check the default build.

### 1.4 The spatial sizes on non-square pixels

Keylight's renders multiply every spatial size (Clip Rollback, the despots, Screen Dilate, Screen
Softness and Screen PreBlur) by the pixel aspect ratio of the source, and apply the result along
both axes: on a source of aspect 2, a Screen Dilate of 2 renders exactly as a dilate of 4 on square
pixels, along $x$ and $y$ alike; on aspects of 0.5 and 1.0667 the factor is the aspect there too.
The project format's aspect plays no part. No coordinate convention gives this factor: a length in
the host's canonical coordinates would be $s/\mathrm{PAR}$ pixels along $x$ and $s$ along $y$, and a
pixel count would ignore the aspect.

The default build counts the sizes in pixels, the same along both axes, whatever the aspect
([section 3](ScreenKeyer.md#3-screen-matte-processing)), as openfx-misc's other filters do; on
square pixels the two builds agree. The compatibility build multiplies them by the source's aspect.
The default is off because, with that factor, the same settings give twice the softness, grow and
despot on an anamorphic plate of aspect 2 as on its desqueezed version, so settings don't carry
across formats.

Tests: the cases `ScreenKeyer PAR 2, …` and `ScreenKeyer PAR of the project, …` (a dilate, a block,
a softness, a pre-blur, both despots and a rollback, at an aspect of 2 and at hostDemo's 16/15), for
the default build at both aspects and for the compatibility build at 16/15 only; the renders
`ScreenKeyer dilate along x at PAR 16/15` and `… along y …` check the default build.

### 1.5 The tuning curve's table

The tuning curve of [section 2](ScreenKeyer.md#2-tuning) is a B-spline in a warped level, which
takes the levels 0, $\mu/2$, $\mu$, $(1 + \mu)/2$ and 1 ($\mu$ the Mid Tones At) to $u = 0$,
$\tfrac14$, $\tfrac12$, $\tfrac34$ and 1. Keylight's renders match that curve sampled on a table of
$n = 1024$ entries whose knots are the entries $\lfloor n q \rfloor$ of the five levels $q$, read
with linear interpolation at $(n - 1)\,v$ for the level $v$: on a ramp of the primary channel
through every entry, they match that rule to $2.5 \times 10^{-7}$ and differ from the warp
evaluated exactly by up to $4.0 \times 10^{-3}$ in the output (Mid Tones At 0.5, gains 0, 2 and 0).
A level $q$ is read at the entry $(n - 1)\,q$ while its knot sits at $\lfloor n q \rfloor$, and the
last entry stops short of $u = 1$, so the curve is shifted from the warp by up to one entry in the
level. The difference in $G$ is about $1.5 \times 10^{-3}$ per unit of gain difference at a Mid
Tones At of 0.5, and grows near 1, where the top piece of the warp has few entries: 0.013 at 0.95,
0.05 at 0.99 and 0.18 at 0.998 per unit of $G_\text{high} - G_\text{mid}$, so up to 0.35 for the
gains 0, 2 and 0.

The default build evaluates the warp exactly, with no table, so that the curve is placed at the
levels that Mid Tones At sets; the compatibility build uses the table.

Tests: the cases `ScreenKeyer shadow gain 1.5`, `… midtones gain 2`, `… highlights gain 0.3`,
`ScreenKeyer tuning, mid tones at …` (0.25, 0.95 and 0), `ScreenKeyer tuning, green, gain 1.5` and
`ScreenKeyer tuning, ramp of every level`; the render `ScreenKeyer tuning at white` checks the
default build.

### 1.6 Sixteen-bit mattes and masks

Under spatial processing (a rollback, a despot, a dilate or a softness), Keylight's renders match a
screen matte truncated to a multiple of $1/65535$ before the processing, and the processed matte
converted to 16 bits again after it: rounded to the nearest step when the softness is its last
stage, truncated otherwise; the clip alone stays in floating point, and the replace colours of
[section 4](ScreenKeyer.md#4-replace-colours) start from the matte before the truncation. They also
match an inside mask and an outside mask truncated to a multiple of $1/65535$. The difference is up
to about $1.5 \times 10^{-5}$ in the matte, below the tests' tolerance, except where a parameter
scales it: a narrow clip window scales the truncation before the processing (by 1000 for a window
of 0.001), a Hard Colour scales the conversion after it, an Inside Replace Colour of -10 or 11
scales the inside mask's truncation to $1.6 \times 10^{-4}$ in the colour, and a large colour
scales the outside mask's. One exception has no rule: after a softness, the renders' bottom row
($y = 0$) is one or two steps lower than the rounded matte, and 3 pixels of the row above it a
tenth of a step lower.

The default build keeps the mattes and the masks in floating point, the precision of the host's
images, so that no setting depends on a quantisation that the images don't have; the compatibility
build truncates them as above.

Tests: four cases on a fine ramp, whose screen matte rises by an eighth of a 16-bit step per pixel
from about 0.3, each a documented expected failure in the default build that passes in the
compatibility mode, except the bottom two rows after the softness: `ScreenKeyer dilate 1, clip
0.3005-0.3015, fine ramp` (the truncation before the processing, through a clip window of 0.001:
527 of 1024 pixels by up to 0.0143 in the default build), `ScreenKeyer dilate 1, Hard Colour 100,
fine ramp` (the truncation after a dilate: 1023 pixels by up to 0.00156), `ScreenKeyer softness 1,
Hard Colour 100, fine ramp` (the rounding after a softness: 68 pixels by up to 0.0025; in the
compatibility mode, the bottom two rows stay a documented expected failure, 35 pixels by up to
0.0028, and the other rows match) and `ScreenKeyer outside mask Luminance, fine ramp, grey 100` (the
outside mask's truncation, on a colour of about 100: 480 pixels by up to 0.00116). The inside
mask's truncation has `test_param_ranges.py`'s renders outside the slider ranges, Inside Replace
Colour -10 and 11, documented differences with a bound of $2 \times 10^{-4}$ in the default build,
which pass in the compatibility mode. On the random test matte, the cases `ScreenKeyer dilate 1,
Hard Colour 11` and `ScreenKeyer softness 1, Hard Colour 11` stay up to $3.4 \times 10^{-4}$ from
both builds after the dilate and up to $5.6 \times 10^{-4}$ after the softness (136 to 552 of
1024 pixels past the tolerance), with no rule found: both are documented expected failures in both
modes, each with its twin.

### 1.7 The range of the size sliders

Keylight describes the sliders of its spatial sizes as spanning 0.028 of the width of the project's
format when the node is created (57.344 for 2048 pixels, -57.344 to 57.344 for Screen Dilate),
whatever the source's format; a node keeps that range when the project's format changes. The default
build describes them as 0 to 50 (-50 to 50 for Screen Dilate), since no OFX descriptor can express a
range relative to a format, and sets them to 0.028 of the source format's width on the hosts that
let a plug-in change a slider's range and give the source format (the project's otherwise), since a
size counts the source's pixels. The compatibility build sets them from the project's width on every
host.

Test: `test_param_ranges.py`, a documented difference of the six size parameters in both builds:
it compares the described ranges, which are the same in both. hostDemo does not report the range
that an instance sets, so the instance's range has no automated test.

### 1.8 Add To Inside Mask with a source alpha out of range

With Source Alpha set to Add To Inside Mask, Keylight's renders match an inside mask
$m + a(1 - m)$ of the mask $m$ and the source alpha $a$ as it is, neither clamped before the sum
nor capped after it: a source alpha of 1.5 extrapolates the colour past the inside replace and
raises the final alpha above 1, the Status view's blue weight goes above 1 too, and a negative sum
gives no inside mask at all.

The default build clamps the source alpha to $[0, 1]$ before the union, so that the inside mask
stays a blend weight within $[0, 1]$, as Source Alpha Normal caps the source alpha at 1 in
Keylight's renders too ([section 5](ScreenKeyer.md#5-masks-and-source-alpha)); a negative source
alpha then adds nothing to the mask. The compatibility build uses the source alpha as it is.

Tests: the cases `ScreenKeyer source alpha Add To Inside Mask, out of range, …` (source alphas
from -1 to 3); the renders `ScreenKeyer Add To Inside Mask above 1` and `ScreenKeyer final alpha
with a source alpha above 1` check the default build.

### 1.9 Source Alpha Normal with a negative source alpha

With Source Alpha set to Normal, Keylight's renders match a result multiplied by the source alpha
capped at 1 but not clamped below 0: a negative source alpha makes the colour and the final alpha
negative. The final alpha caps only the colour term at 1, $\max(\alpha_3, \min(\max_i C_{3,i},
1))$, so it keeps that negative value.

The default build clamps the source alpha to $[0, 1]$, so that the result stays a coverage within
$[0, 1]$, as for a source alpha above 1; the compatibility build clamps it at 1 only.

Tests: the cases `ScreenKeyer source alpha Normal, out of range, …` (source alphas from -1 to 3);
the renders `ScreenKeyer source alpha Normal above 1` and `ScreenKeyer source alpha Normal below
0` check the default build.

### 1.10 The grows at a crop's edges

With a crop, whatever its methods, Keylight's renders match grows (those of Clip Rollback, the
despots and Screen Dilate, [section 3.1](ScreenKeyer.md#31-the-grow-operator)) that read each pixel
outside the kept rectangle as the nearest kept pixel: the rectangle's edges are repeated, at every
grow of the processing, on its four sides, also on a side that lies on the image's edge and on an
axis that the crop leaves whole, where the edges of an image without a crop skip the pixels outside
it. The Repeat method shows that same matte outside the rectangle, but the renders read the nearest
kept pixel with the other methods too: not the Edge Colour of the Colour method, nor the pixel that
Reflect or Wrap maps a pixel two or more steps out to. Two other models differ from the renders by
more than 0.6 on the despots: one that grows the cropped source as one image, its pixels outside the
rectangle mapped by the Repeat, Reflect or Wrap method, and one that repeats the edges once, before
the whole processing, rather than at each grow; and a model that repeats only the sides inside the
image differs from the renders at 9 to 14 pixels when a crop side lies on the image's edge. The
model above matches every grow measured with a crop, of sizes 0.53 to 3.2 and with each method,
except where the grow differs on the whole image too (section 3); measured 2026-12-20.

The default build processes the kept rectangle as an image of its own, its edges skipped as those of
the image ([section 7](ScreenKeyer.md#7-source-crops)), so that a pixel at a crop's edge is processed
as the same pixel at the image's edge. The compatibility build repeats the kept rectangle's edges at
each grow.

Tests: the cases `ScreenKeyer crop Repeat, Repeat, dilate 0.75`, `ScreenKeyer crop Repeat,
Repeat, left 0, dilate 0.75`, `ScreenKeyer crop Colour, Colour, despot black 0.75` and `ScreenKeyer
crop Wrap, Reflect, dilate -1.2`, and in the compatibility mode `ScreenKeyer crop Colour, Colour,
rollback 1`, whose rollback of 1.067 reaches two pixels.

## 2. Behaviours that both builds follow

Section 1 listed the behaviours that only one build reproduces. Both builds follow Keylight's
renders in the behaviours below: each is a property of the method that users can rely on, with no
alternative that would be more right, or a case outside the normal range of the inputs whose
alternative would be a guess.

**The grow skips dominated offsets.** The grow operator behind Screen Dilate, the despots and the
rollback ([section 3.1](ScreenKeyer.md#31-the-grow-operator)) skips a kernel offset whose left or
lower neighbour has a larger weight and a matte value at least as large. That makes it non-monotone
on grey mattes (at a Screen Dilate of 1.7, a pixel whose neighbours at $(2, 0)$ and $(2, 1)$ have
mattes of about 0.99 and 1 grows to 0.835, and raising the first to 1 lowers it to 0.700), but keeps
a straight edge closer to its sub-pixel coverage: at a size of 0.75 the pixel just past the edge is
0.834, against an ideal 0.75 and 0.890 without the skip. Tests: the cases `ScreenKeyer dilate 0.6,
step`, `… 0.75, step` and `… 1.3, step`, `ScreenKeyer dilate 1.7, grow pair 0.99` and `…, grow pair
1` (the drop above, in Keylight's renders as in ScreenKeyer's), and the render `ScreenKeyer grow
skip`.

**The core rectangle comes first.** From a size of $\sqrt 2$ up, where the offset $(1, 1)$ is within
the size, the renders match a chain that visits a core rectangle of offsets first, then the others
in raster order. The rule was read off pairs of grey pixels: every output pixel that two grey pixels
reach tells which of the two offsets the chain visited first; erosions of 1.413 and 1.416 on the
grey matte place the start between them. Tests: the cases `ScreenKeyer dilate 2.5`, `ScreenKeyer
dilate 2.5, cells`, `… 3.5, cells`, `… 4, cells`, `ScreenKeyer dilate 1.45, random`, `… -1.45,
random` and `… 1.375, random`.

**The Screen Balance follows the Screen Colour.** Each edit of the Screen Colour in Keylight's panel
sets the Screen Balance to 0.95 when the colour's blue is the largest of its channels, and to 0.5
otherwise, until the balance is set by hand; a scripted change of the colour does not ([section
1.1](ScreenKeyer.md#11-balance-weights-and-saturation)). This was measured by hand in the panel; the
comparison cases set the balance explicitly. Tests: the renders `ScreenKeyer balance from a blue
screen` and its three neighbours, for ScreenKeyer's rule.

**Masks outside their region of definition.** ScreenKeyer reads a mask as transparent black outside
its region of definition, as the OpenFX specification asks of a plug-in that gets no image there
("assume the image was black and transparent", `kOfxStatFailed` of `clipGetImage` in
`ofxImageEffect.h`), so an inverted component is 1 there
([section 5](ScreenKeyer.md#5-masks-and-source-alpha)). With a mask that is black outside a box
smaller than the source (a Crop with a black outside on Keylight's side), Keylight's renders match
ScreenKeyer's; they don't show how Keylight reads pixels that its host does not supply, which that
host never leaves undefined. Tests: the cases `ScreenKeyer inside mask, Inverted Luminance, smaller
than the source` (and its Combined Matte) and `ScreenKeyer outside mask, Inverted Alpha, smaller
than the source`, and the render `ScreenKeyer inverted mask outside its region of definition`.

**Non-finite source alphas.** hostDemo feeds finite values only, so NaN and infinite source alphas
have no test: ScreenKeyer's rule for them (they add nothing to the inside mask, and Normal ignores
them) is its own ([section 5](ScreenKeyer.md#5-masks-and-source-alpha)).

**NaN under spatial processing.** On a flat matte of 0.5, a NaN pixel softens, grows, erodes and
closes in Keylight's renders exactly as a pixel of matte 1 (within $4.6 \times 10^{-5}$), and the
maxima of a matte and a colour drop a NaN channel and keep a NaN matte ([section
9](ScreenKeyer.md#9-edge-cases)). Both builds follow this. It has no automated test: hostDemo
accepts only finite inputs, and a finite source never gives a NaN matte; the measurement is a
single-threaded render of that flat matte with one NaN pixel.

**Unpremultiply Result down to $2^{-24}$.** The renders match a division of the colour by every
final alpha of at least $2^{-24}$ in magnitude, however small, and a colour of 0 below it: a pure
screen colour keys to an alpha of exactly 0, and the alphas that an outside mask or a source alpha
makes tiny are divided back to the foreground's colour. ScreenKeyer uses the same threshold, the
spacing of single-precision values just below 1, below which an alpha is a rounding residue
([section 6](ScreenKeyer.md#6-views)). Tests: the cases `ScreenKeyer unpremultiply, tiny alphas`,
`…, pure screen` and `…, tiny source alphas`.

**The inside mask adds to the processed matte.** The renders match an inside mask that raises the
processed matte, not the Screen Matte view's $\max(\alpha_s, \max_i C_i)$ ([section
5](ScreenKeyer.md#5-masks-and-source-alpha)). Tests: the cases `ScreenKeyer inside mask, clip black
0.5` and `…, Combined Matte`, and the render `ScreenKeyer inside mask on the processed matte`.

## 3. Differences that no build reproduces

Section 2 ended the list of behaviours that ScreenKeyer follows. Neither build reproduces the
differences below, because no rule is known that would reproduce them, or because they are
rounding, which ScreenKeyer does not copy: some change with the number of render threads, some are
rounding residues, the grow differs on a few pixels of grey mattes, and the others are defects at an
edge of the image or of the inputs' range whose rule was not found.

**Renders that change with several threads.** With several render threads, Keylight's renders of the
grow can change from one render to the next, along rows whose place moves with the number of
threads: at four threads, on the grey steps of the tests, by up to 0.028 for a Screen Dilate of 2;
at eight, two renders of the case `ScreenKeyer dilate 2, random` differ on 4 pixels, by up to 0.058;
the rollback and the despots gave the same renders every time on the images measured. They are not
deterministic, so no build can reproduce them. The single-threaded renders are deterministic, and
ScreenKeyer follows them; its own results do not depend on threads or tiles. Test: every comparison
case renders Keylight with one thread, and two full runs gave the same results.

**Rounding residues of the final alpha.** Where the source alpha is 0 under Source Alpha Normal,
some of Keylight's final alphas are residues of $3 \times 10^{-8}$ or $6 \times 10^{-8}$ instead of
0, and Unpremultiply Result divides them into the colour of the matte before the source alpha; no
rule was found for which pixels keep a residue. ScreenKeyer's alpha there is 0, and its
unpremultiplied colour 0. Test: the case `ScreenKeyer unpremultiply, source alpha Normal, every
stage`, a documented expected failure (80 of 1024 pixels differ, by up to 1 in colour).

**Screen colours whose saturation is a rounding residue.** The screen (0.1, 0.7, 0.7) at a balance
of 1 has a saturation of exactly 0 in ScreenKeyer's arithmetic at every Screen Gain, since its
gained screen colour keeps its two equal channels equal, but Keylight's renders follow the sign rule
of section 1.3 at a gain of 1 only: at 1.5 they key nothing, and at 0.5 they keep the alpha but
despill the colour of the keyed pixels by a huge ratio, up to $2.3 \times 10^6$, as a ratio to a
tiny residue would. Where ScreenKeyer's own saturation is a residue, the renders follow its sign in
some cases only: (0.1, 0.3, 0.9) with an Alpha Bias of (0.5, 0.1, 0.3), a residue of
$+2 \times 10^{-7}$, and (0.2, 0.9, 0.3) with (0.5, 0.3, 0.1), $-2 \times 10^{-7}$, match both
builds, but (0.1, 0.6, 0.2) with (0.5, 0.3, 0.1), $+5 \times 10^{-8}$, keys 34 of 1024 pixels in
both builds that the renders keep opaque. No rule is known for the sign of Keylight's residue, so
neither build reproduces it. Tests: the cases `ScreenKeyer zero-saturation screen, gain 1.5`
(matches the default build; in the compatibility mode a documented expected failure, 829 of 1024
pixels by up to 1), `…, gain 0.5` (the alpha, matches both builds), `…, gain 0.5, rgb` (a documented
expected failure in both modes: the colour of 829 pixels, by up to $2.3 \times 10^6$; the
compatibility build's colour is infinite there, so that mode has no bound), `ScreenKeyer saturation
residue` (a documented expected failure in both modes, 34 pixels by up to 1), and `ScreenKeyer
larger saturation residue` and `ScreenKeyer negative saturation residue` (both match both builds).

**The pre-blur and non-finite or huge values.** In Keylight's renders with a pre-blur, a NaN or an
infinite source channel spoils the matte over the whole quadrant above and to the right of it, and
finite values of $10^6$ leave residues in the matte along the blur's passes. The rule is known only
in part: the quadrant of a NaN, measured at three sizes, but not the mix of infinities and NaN that
an infinite channel leaves there, nor the residues, which come from the order of a running sum.
ScreenKeyer's blur counts a NaN as 0 and spreads nothing, and leaves no residue
([section 8](ScreenKeyer.md#8-pre-blur)). hostDemo feeds finite values only, so the non-finite
values have no automated test; the measurement is single-threaded renders of a 40 by 40 image with
one special pixel, at pre-blurs of 0.5, 1 and 2. Test: the case `ScreenKeyer pre-blur 2, a pixel of
1e6`, a documented expected failure: 128 of its 1024 pixels differ, by up to 0.0144, which its twin
bounds.

**The last column at a non-square input aspect.** At an input pixel aspect ratio of 16/15 (that of
hostDemo's project) on a source 32 pixels wide, Keylight's renders lose the input's last column:
with no spatial stage and no pre-blur, the source reads as transparent black there (colour 0, and
the alpha of a black pixel); with any spatial stage, the source keeps the column, but the InM,
OutM and Bg inputs still read as transparent black there. It is the input's aspect that matters,
not the project's: a square source under a project of aspect 16/15 loses nothing. Which widths and
aspects lose a column follows no rule found: at 16/15, widths of 30, 32, 33 and 40 pixels lose one
and 31 does not; at 1.2, 30, 31 and 40 do; at 1.1, 30, 32, 33 and 40; at 4/3, 1.5, 0.9, 0.5 and 2,
none of these widths does. ScreenKeyer keeps the column in both builds. Tests: the case
`ScreenKeyer PAR of the project`, and in the compatibility mode `ScreenKeyer pre-blur 3, inside
mask` and `…, 3.2, inside mask` (the inside mask of 0 in the last column), documented expected
failures whose twins compare the other columns at the standard tolerance; the pre-blur cases have a
second twin on the last column, where 25 of the 32 pixels differ, by up to 0.343, and the last
column of `ScreenKeyer PAR of the project`, where all 32 pixels differ by up to 1, has no bound.

**A Screen Softness past the image size.** Up to a box radius of the image size less one (31 on a
32-pixel image, a softness of 93), the renders follow the radius, as ScreenKeyer's do. From a radius
of 32 on, ScreenKeyer's blur stops growing ([section 3.3](ScreenKeyer.md#33-softness)), but the
renders keep changing up to a radius of about 100, and the values they settle on match ScreenKeyer's
only on an image that is constant along $y$: on a vertical step, within $5.1 \times 10^{-4}$ at
radii of 100 and 210 (0.115 apart at 32); on the 32 by 32 block, every pixel differs by up to 0.034.
No rule was found, and real settings never reach it (above a softness of 5757 on a 1920-pixel axis).
Tests: the cases `ScreenKeyer softness 93, block` (matches the default build; in the compatibility
mode, at a radius of 33, a documented expected failure, every pixel by up to 0.021) and `ScreenKeyer
softness 300, block` (a documented expected failure, every pixel by up to 0.034), and
`test_param_ranges.py`'s Screen Softness 630.784 on the step, a documented difference with a bound
of $6.2 \times 10^{-4}$.

**The grow on a few pixels of grey mattes.** The chain of section 2 (the core rectangle first, then
the other offsets in raster order) matches every pixel of the binary test images and of the pairs of
grey pixels, and all but a few pixels of the grey mattes. On the 32 by 32 grey test matte, one pixel
differs by $1.6 \times 10^{-4}$ at a Screen Dilate of 2, and one to three pixels at the dilations of
1.45 to 2.13, by up to 0.021, with or without a crop. On a grey matte of finer random levels, 11
pixels differ at a dilation of 3, by up to 0.042, and 7 at an erosion of 1.45, by up to 0.015;
renders of the dilations and erosions of 1.45 to 3 on two other such mattes, which are not test
cases, differ in the same way, on 1 to 11 pixels per render (measured 2026-12-22). Most of these
pixels match the same chain in which one grey pixel of the core's middle column is counted later
than the others, as if it were lower than its row neighbour, for some output pixels only: no rule
was found for which. In the compatibility mode, at the scaled sizes of 3.2 and -1.547, 3 pixels
differ by up to 0.028 and 7 by up to 0.0103. One of these differences is a defect: on runs of grey
levels along $x$, the erosion by 3 differs at one column, in the two rows above a lower boundary of
the runs, by 0.0475, where Keylight's renders give 0.4953, above that pixel's own matte of 0.4478,
which no erosion reaches: the chain starts from the pixel's own value (the centre, of weight 1) and
only rises, so an erosion, $1 - \mathrm{grow}(1 - a)$, never exceeds the pixel's matte. The boundary
is the image's bottom edge in the test, and a band of matte 1 placed below the runs moves the
difference above it; the top edge gives none, and neither do the same runs along $y$, so it is an
asymmetry along $y$. A Clip Rollback of 3, which erodes by 3, then differs next to that column, by
up to 0.0945. ScreenKeyer keeps its chain in both builds. Tests: the cases `ScreenKeyer dilate 2,
random` (it matches in the compatibility mode, at 2.133), `ScreenKeyer dilate 1.45, random`,
`ScreenKeyer dilate 1.375, random` (in the compatibility mode, at 1.467), `ScreenKeyer dilate 3,
grey random`, `ScreenKeyer dilate -1.45, grey random`, `ScreenKeyer dilate -3, grey runs` and
`ScreenKeyer rollback 3, clip 0.15-0.55, grey runs`, documented expected failures whose twins bound
the pixels that differ.
