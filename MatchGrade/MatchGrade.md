# MatchGrade: the algorithm

## TL;DR

MatchGrade computes a colour grade that takes the colours of a Source clip to those of a Target
clip, a graded copy of the Source or a different clip, and applies it to the Source as a 3D lookup
table (LUT), to which an ASC Color Decision List (CDL) can be fitted, both exportable for
OpenColorIO. Its first two tasks follow the parameters of a reference implementation, and a third
runs the published distribution transfer of Pitié, Kokaram and Dahyot. This document describes the
default build; [MatchGrade: the compatibility build](MatchGrade-compat.md) lists what changes with
`MATCHGRADE_NX_COMPAT`, and [MatchGrade: a tutorial](MatchGrade-tutorial.md) uses the three tasks
step by step on frames of Tears of Steel, from reproducing a regrade to exporting the grade.

## Summary

The plug-in has two phases. The *analysis* runs when the user presses Analyze Reference Frames, or
on every frame in Auto-analyze Per Frame mode. It reads the Source and Target pixels of the
reference frames and writes the *stored analysis*: the node values, a weight per node, the
domain (the per-channel range of the Source), the log flag and the trust threshold. The
*application* runs on every render and reads only that stored analysis and the CDL parameters, so
a change to a parameter that configures the analysis (Pre LUT, LUT Resolution, the task) does not
change the render until the next analysis.

The application (section 4) turns each Source colour into a table coordinate and interpolates the
eight nodes around it. Outside the domain it follows the secant through the grade at the clamped
colour and at a point $1/n$ back inside, in Source values, with either pre-LUT. With the log
pre-LUT, the nodes sit at equal steps of Cineon code but the interpolation weights are computed in
linear values. A mask taken from the Source alpha selects the graded pixels, the output alpha is
always the Source's, and a node that has never been analysed passes the Source through unchanged.

The analysis of Match Graded Source (section 5) pairs Source and Target pixels by their absolute
coordinates, leaves out masked-out and non-finite samples, takes the domain over every finite Source
pixel, splats each sample onto its eight nodes with trilinear weights, trusts each node whose weight
exceeds $\tau = \mathrm{clamp}(2\lfloor N/n^3\rfloor, 10, 100)$, and fills the others from the
trusted offsets. Match Different Clip (section 6) splats both clips onto their own lattices and
moves the Source nodes along a fixed sequence of rotated bases, matching one 1D distribution per
axis and per iteration, in RGB, YUV or CIE L\*a\*b\*. Match Different Clip (Pitié) (section 12) runs
the published iterative distribution transfer on bounded subsets of the two clips' pixels, in
ACEScct by default, along an optimised table of rotations, and either bakes the result into the
table or applies it exactly per pixel, optionally regraining the frame. Auto Detect (section 7)
chooses between the linear and the log pre-LUT from the distribution of the Source's per-pixel mean.
The CDL fit (section 8) is a bounded least-squares fit to the trusted nodes, run to convergence,
which honours the locks. Reference frames pool their samples (section 9). Align Target to Source
(section 10) estimates a scale per axis and a translation by phase correlation and applies them
inside the plug-in. The exports (section 11) write a `.csp` LUT and an ASC `.cc` CDL that
OpenColorIO reads. Section 13 lists the parts of the design that are known to give other numbers
than the reference implementation whose parameters the plug-in follows, or whose reference rule was
never measured, and section 14 the tests.

## Introduction

The plug-in's parameters, their defaults and its first two tasks follow those of a commercial MatchGrade
node, the reference implementation, so that a user who knows that node, or follows its user guide,
finds the same controls and gets the same kind of result. The equations below were derived from
black-box renders of the reference implementation: the same inputs given to both, the stored
tables read back, and the rules fitted until they reproduced the renders. The study used only the
reference's shipped documentation, its scripting interface and its renders. Every statement below
about the reference implementation is a statement about those renders: "the reference does $X$"
means that a model with that rule reproduces them, not that its code is known to compute it that
way.

Where the reference's renders showed a glitch or a bug, the plug-in does not copy it; those
choices, and the build that reproduces the reference's rule where it is known, are the subject of
[the companion document](MatchGrade-compat.md). Where the reference's rule is not known, or was not
measured, the plug-in uses a rule of its own, and its code carries a `// NOT-REFERENCE-MATCH:`
comment that names the section of this document; section 13 lists them.

The document follows the data. Section 1 lists the inputs and the parameters, and section 2 the
pipeline. Section 3 describes the stored analysis, which every other stage reads or writes.
Section 4 describes the application, sections 5 and 6 the two analyses, section 7 Auto Detect,
section 8 the CDL, section 9 the reference frames and the per-frame mode, section 10 the
alignment and section 11 the exports. Section 12 describes the third task, Match Different Clip
(Pitié), which follows a published method instead of the reference. Section 13 gives the known
limitations and section 14 the tests. The parameters are listed in an appendix, the alignment's
steps in another, and the runs behind each measured number in
[Sources of the measurements](#sources-of-the-measurements).

Throughout, $x = (x_r, x_g, x_b)$ is a Source colour, $c$ a channel, $n$ the LUT Resolution (the
number of nodes per axis), $L_{ijk}$ the stored value of node $(i, j, k)$, $P_{ijk}$ its position,
$[\ell_c, h_c]$ the domain of channel $c$, $T(x)$ the grade that the table defines inside the
domain, and $\lambda = 1/n$ the length of the extension's secant.

## 1. Inputs and parameters

Code: [`describeInContext`](MatchGrade.cpp#L2908-L3134).

The plug-in has two clips, Source and Target, and three tasks: Match Graded Source (section 5),
Match Different Clip (section 6) and Match Different Clip (Pitié) (section 12); a build with
`OFX_LICENSE=COMMERCIAL` has only the first two (section 12). There is no
separate mask clip: the mask is the Source's alpha in Match Graded Source, and the alpha of both
clips in the other two tasks. Output
chooses between the Matched result, the Source and the Target, the last two passed through
unchanged. The plug-in has only the general context, since an OpenFX filter has exactly one input
besides its output, and it renders 8-bit, 16-bit and float images; whatever the depth, the analysis
computes in float and double precision, and the application in double precision.
The two clips may differ in depth, components (RGB or RGBA) and pixel aspect ratio
([`getClipPreferences`](MatchGrade.cpp#L2347-L2374)): the output has the depth, components, pixel aspect
ratio and premultiplication of the clip it shows (the Target with Output set to Target, else the
Source), so that connecting a Target changes the grade measured on it but never the output's format,
and the Target is read at its own depth and pixel aspect ratio (an RGB Target has alpha 1). A host
that maps every clip to one depth or pixel aspect ratio does so before the plug-in reads them; a
host that keeps the output in other components or another depth than the Source's gets the Source
converted (an RGB Source has alpha 1).

The parameters split into those that configure the next analysis and those that the render reads.
Task, the reference frames, Pre LUT, LUT Resolution, Colourspace, Iterations, the alignment's
Scale, Translation and Crop Target, and the parameters of Match Different Clip (Pitié) other than
Apply, Regrain and Smoothness only configure the next analysis; changing them after an
analysis does not change the render, and the status line asks for a new analysis (a change of
Mask does too, since it also selects the samples of the next analysis). The render
reads the stored analysis, Output, Transform (3D LUT or CDL), the four CDL terms, Mask, Apply
Grade to Masked Region, Show Aligned Target, and the Pitié task's Apply, Regrain and Smoothness;
Mask also selects the samples of the next analysis. Analysis changes the render at once when it
selects Auto-analyze Per Frame, since each rendered frame is then analysed (section 9); in that
mode, Pre LUT and LUT Resolution change the render at once too, since they configure each rendered
frame's analysis.

A CDL term that its lock disables in the panel still renders when a script sets it: the lock
protects the term from the next fit, not from the user. The CDL terms keep rendering after a Pre
LUT change to another pre-LUT than the analysis used, which disables them in the panel until the
next analysis or until that pre-LUT is selected again, because the stored grade stands until
then. The panel's sliders stop at 64 for LUT Resolution and 20 for Iterations; a
script may set more, up to the hard limits of 128 and 100 (the appendix).

### 1.1 The panel

Code: [`applyPanelStates`](MatchGrade.cpp#L1410-L1491), [`changedParam`](MatchGrade.cpp#L1494-L1568).

The plug-in sits in the host's Color menu (`kPluginGrouping` "Color", like openfx-misc's other
colour plug-ins), and its parameters follow the reference's knob order, with the plug-in's own
parameters inserted where they belong; the appendix lists them in that order with their script
names, which the parity tests check.

Each input has a list of reference frames with two buttons, Add Current Frame and Remove Current
Frame, which add or remove the frame the host is showing; the Target's list and buttons belong to
the two Match Different Clip tasks. A new node has no reference frame. The panel follows the
rules of the reference's panel for what is shown and what can be used. The plug-in applies them
whenever a parameter changes and when the node is made, so that a node made by a script has the
panel of a node made from the menu. That is the plug-in's choice: the reference sets these states
only once the node's panel has been opened, and a node that a script makes keeps every parameter
enabled and visible until then (a glitch that the plug-in fixes, section 13). None of these states changes a render. The rules:

- Transform, Pre LUT, LUT Resolution, Colourspace, Iterations and Analyze Reference Frames are
  disabled until a Source reference frame is added, and in the two Match Different Clip tasks until
  a Target reference frame is added too; in those tasks, with no Target reference frame, the CDL
  terms, their locks, `cdlError` and Recalculate CDL are disabled as well. In Auto-analyze Per
  Frame, Pre LUT and LUT Resolution are enabled without a reference frame, since that mode analyses
  every rendered frame, and so are the CDL terms and Recalculate CDL, though they are hidden in that
  mode (below), so that they are ready when Transform or the mode changes.
- Apply Grade to Masked Region is shown only when Mask is Alpha or Inverted Alpha.
- The Target's reference frames and their buttons are shown in both Match Different Clip tasks,
  Colourspace and Iterations only in Match Different Clip, and the Pitié parameters only in Match
  Different Clip (Pitié); Align Target to Source,
  Scale, Translation, Crop Target and Show Aligned Target only in Match Graded Source. Analysis is
  shown in every task, and disabled in the two Match Different Clip tasks, so that the panel still
  shows which kind of analysis they use.
- The CDL terms, their locks, `cdlError` and Recalculate CDL are shown only with Transform set to
  CDL, and enabled only after an analysis. A Pre LUT change after an analysis to another pre-LUT
  than the analysis used disables them, and selecting the analysis's pre-LUT again enables them
  (they keep rendering, as above); a lock disables its own term. Auto Detect is compatible with
  every analysis, since the analysis stores the pre-LUT that it used (the log flag of section 3);
  Linear and Logarithmic are compatible only with an analysis that used them.
- `cdlError` and Pre LUT Used are read-only displays, disabled in every state.
- Auto-analyze Per Frame hides the reference frames and their buttons, Transform, Analyze
  Reference Frames, the export controls and Pre LUT Used, and, with Transform set to CDL, the CDL
  terms, their locks, `cdlError` and Recalculate CDL: the per-frame grade is rendered as a table,
  is not stored and cannot be exported (section 9).

The export controls (section 11) are a file path, whose extension chooses the format (`.csp` or
`.cube` for the 3D LUT, `.cc`, `.ccc` or `.cdl` for the CDL), and a Write button; Transform chooses
which of the two grades they offer, and both are enabled only after an analysis. Import has its own
file path and button. The reference's buttons that create OCIO nodes have no OpenFX counterpart
(section 11).

A read-only choice, Pre LUT Used, shows which pre-LUT the last analysis used (Linear or
Logarithmic), so that Auto Detect's choice is visible. It is hidden in Auto-analyze Per Frame, where
each rendered frame makes its own choice: OpenFX lets a plug-in set a parameter only from an
instance-changed or interact action, not from its render (the note on `paramSetValue` in the OpenFX
header `ofxParam.h`), so the field could not follow the frames. The status line says what the node
needs or did: before any analysis, to add a reference frame and press Analyze Reference Frames;
after a successful analysis, the task, the pre-LUT used, the LUT Resolution and the number of
trusted nodes; after a failed or refused one, its reason (no Source or no Target sample selected,
inputs of different formats without the alignment, a bad stored block); and, once a parameter that
only configures the next analysis has changed, that a new analysis is needed.

## 2. The pipeline

Code: [`analyze`](MatchGrade.cpp#L2007-L2061), [`renderForDepth`](MatchGrade.cpp#L2480-L2583).

The diagram shows the stages in the order the data flow through them, each labelled with its
section.

```mermaid
flowchart LR
  S[Source frames]
  T[Target frames]
  S --> D[Domain, 5.2]
  S --> SP[Splat onto the nodes, 5.3]
  D --> SP
  T --> AL[Align Target to Source, 10]
  AL --> SP
  S --> DC[Match Different Clip, 6]
  T --> DC
  S --> PT[Match Different Clip Pitié, 12]
  T --> PT
  PT --> ST
  S --> AD[Auto Detect, 7]
  AD --> D
  AD --> DC
  D --> DC
  SP --> TH[Threshold and node means, 5.4]
  TH --> F[Fill of untrusted nodes, 5.5]
  F --> ST[(Stored analysis, 3)]
  DC --> ST
  ST --> CDL[CDL fit, 8]
  ST --> A[Application, 4]
  CDL --> A
  X[Source at render time] --> A
  A --> O[Matched output]
```

The analyses differ up to the stored analysis; every stage after it, the CDL fit and the
application, is shared by all three tasks, except that Match Different Clip (Pitié) can also apply
its transport exactly and regrain the result (sections 12.6 and 12.7).

## 3. The stored analysis

Code: [`serialize`](MatchGradeAnalysis.cpp#L179-L211), [`parse`](MatchGradeAnalysis.cpp#L214-L289), [`loadAnalysis`](MatchGrade.cpp#L1327-L1357).

The analysis lives in one parameter of the plug-in, so that it is saved with the project and is
part of the host's render cache key. On hosts that support OpenFX 1.5 Bytes parameters, it is a
Bytes parameter; on others (`defineBytesParam` returns NULL), a hidden string parameter holds the
same block in base64 (the standard alphabet of RFC 4648, with padding and no line breaks). A node
that has never been analysed holds an empty parameter. The block is little-endian throughout:

| Offset (bytes) | Size | Field |
|---|---|---|
| 0 | 4 | the ASCII magic `MGRD` |
| 4 | 4 | format version, uint32, 1 |
| 8 | 4 | $n$, uint32 |
| 12 | 4 | flags, uint32: bit 0 is the log flag, bit 1 says that a transport follows the CRC (section 12.5), the other bits are 0 |
| 16 | 4 | the trust threshold $\tau$ (section 5.4), uint32 |
| 20 | 48 | the domain, six float64: $\ell_r, \ell_g, \ell_b, h_r, h_g, h_b$ |
| 68 | $12n^3$ | the node values, float32, three per node (red, green, blue) |
| $68 + 12n^3$ | $4n^3$ | the node weights, float32 |
| $68 + 16n^3$ | 4 | CRC-32 of every byte before it, uint32 |

Nodes are stored with the red index fastest: node $(i, j, k)$ is entry $i + n j + n^2 k$, the
order of the `.csp` body (section 11). The CRC is the one of zlib and PNG (reflected polynomial
`0xEDB88320`, initial value and final exclusive-or `0xFFFFFFFF`; the CRC of the ASCII string
`123456789` is `0xCBF43926`). The block is $72 + 16n^3$ bytes: 0.52 MB at $n = 32$, 4.2 MB at
$n = 64$ and 33.6 MB at the hard maximum $n = 128$. A block that fails its CRC, has another
magic, an unknown version or a size that does not match $n$ and the flags is ignored, with a status message,
and the node renders as if it had never been analysed. The plug-in neither reads nor writes the
reference implementation's own saved state.

With the log flag on, the domain and the node values are Cineon code values $v$ (code value /
1023), with black 95, white 685 and a density of 0.002 per code value at a negative gamma of 0.6:

```math
\mathrm{lin}(v) = \frac{10^{(1023 v - 685)\,0.002/0.6} - \beta}{1 - \beta},
\qquad \beta = 10^{(95 - 685)\,0.002/0.6} \approx 0.0107978 .
```

Its inverse clamps the argument of the logarithm at $10^{-6}$:

```math
C(x) = \frac{1}{1023}\Bigl(685 + \frac{0.6}{0.002}\,\log_{10}\max\bigl(x(1 - \beta) + \beta,\ 10^{-6}\bigr)\Bigr),
```

so that $C(x) = -1.0899$ for every $x \le -0.010915$, the value where $x(1 - \beta) + \beta$ reaches
$10^{-6}$. Code 1 is the linear value 13.52.

## 4. Application

The application is the same for all three tasks: it reads only the stored analysis, except that
Match Different Clip (Pitié) can also apply its transport exactly and regrain (sections 12.6 and
12.7). Inside the domain
it interpolates the table between nodes at equal steps in linear values (section 4.1) or in code
(section 4.2), with weights computed in linear values in both; outside, both pre-LUTs share one
extension rule.

### 4.1 Linear pre-LUT

Code: [`Lut::Lut`](MatchGradeCore.cpp#L173-L198), [`Lut::apply`](MatchGradeCore.cpp#L254-L327).

With the log flag off, each channel's coordinate in node units is

```math
u_c = \frac{x_c - \ell_c}{h_c - \ell_c}\,(n - 1),
```

and inside the domain the output is the trilinear interpolation of the eight nodes around $u$:

```math
T(x) = \sum_{\epsilon \in \{0, 1\}^3} \omega_{\epsilon_r}(f_r)\,\omega_{\epsilon_g}(f_g)\,\omega_{\epsilon_b}(f_b)\; L_{i+\epsilon_r,\,j+\epsilon_g,\,k+\epsilon_b},
\qquad \omega_0(f) = 1 - f,\quad \omega_1(f) = f,
```

with $i = \min(\max(\lfloor u_r \rfloor, 0), n - 2)$, $f_r = u_r - i$, and likewise $j$, $f_g$ in
green and $k$, $f_b$ in blue.

Outside the domain, the grade continues along a secant. Let $x^{\mathrm c}$ be $x$ clamped to the
domain, $e = x - x^{\mathrm c}$ the excess in Source values and $\hat e = e/\lVert e\rVert$ its
direction, with the Euclidean norm. The output extends the grade from $x^{\mathrm c}$ along the
difference with an inner point, $\lambda = 1/n$ back inside along $\hat e$ and clamped to the
domain:

```math
y = T(x^{\mathrm c}) + \frac{\lVert e \rVert}{\lambda}\,\Bigl(T(x^{\mathrm c}) - T\bigl(\mathrm{clamp}(x^{\mathrm c} - \lambda\,\hat e)\bigr)\Bigr),
\qquad \lambda = 1/n .
```

The denominator stays $\lambda$ even where the clamp shortens the step. In one channel, a colour
$x$ above the range's top $h$ gives the inner point $\max(h - \lambda, \ell)$, which may be several
cells below $h$ when the range is narrow, and the output

```math
y = T(h) + n\,(x - h)\,\bigl(T(h) - T(\max(h - \lambda, \ell))\bigr).
```

On a range at least $\lambda$ wide this is the straight line through the two points; on a range
narrower than $\lambda$ it is flatter than that line by the factor $`(h - \ell)\,n`$, for example
0.064 for a constant channel (a domain 0.002 wide, section 5.2) at $n = 32$. The grade's slope near
the edge carries on without limit, and nothing is clamped. Extrapolation beyond the analysed range
has no right answer; this one keeps the grade continuous, follows its trend near the edge, and
gives the identity outside the domain when the analysis is the identity on a domain at least
$\lambda$ wide in every channel.

### 4.2 Log pre-LUT

Code: [`cineonLin, cineonCode`](MatchGradeCore.cpp#L159-L168), [`Lut::apply`](MatchGradeCore.cpp#L254-L327).

With the log flag on, the nodes sit at equal steps of Cineon code, at the linear positions
$`p_{c,i} = \mathrm{lin}(\ell_c + i\,(h_c - \ell_c)/(n - 1))`$, but the grade between them is
interpolated in *linear* values. The cell $i$ is the one of the positions $p_{c,\cdot}$ that holds
$x_c$, clamped to $[0, n - 2]$, the fraction is
$f_c = (x_c - p_{c,i})/(p_{c,i+1} - p_{c,i})$, and the node values are linearised before the
weighted sum:

```math
T(x) = \sum_{\epsilon \in \{0, 1\}^3} \omega_{\epsilon_r}(f_r)\,\omega_{\epsilon_g}(f_g)\,\omega_{\epsilon_b}(f_b)\; \mathrm{lin}(L_{i+\epsilon_r,\,j+\epsilon_g,\,k+\epsilon_b}).
```

The log scale thus only decides where the nodes are: it puts more of them in the dark values,
where a log-encoded grade changes fastest.

Outside the domain, the extension is the secant of section 4.1, in Source values, whichever
channels are out and on whichever side: $x^{\mathrm c}$ is $x$ clamped to the linear domain
$[p_{c,0}, p_{c,n-1}]$, the inner point lies $\lambda = 1/n$ back along $\hat e$ in Source values,
clamped to that domain, and $T$ is the interpolation above. The two pre-LUTs thus differ only
inside the domain. The rule is continuous, and it keeps the identity of an identity analysis
outside the domain (on a linear domain at least $\lambda$ wide in every channel), as in section 4.1.

The secant does not depend on the width of the cells, which matters at the bottom of a log table.
Because of the clamp of the logarithm (section 3), a Source whose minimum lies below $-0.010915$,
as the few negative pixels of real plates often do, stores the code $-1.0899$ as its minimum, and
the lowest cell is then of the order of $10^{-6}$ wide in linear values ($6.3\times 10^{-6}$ at
$n = 8$ and $0.57\times 10^{-6}$ at the default $n = 32$, for a domain whose top is the linear
value 1). An extension that stepped back a fixed fraction of a cell, rather than a fixed distance
in Source values, would divide by that width.

### 4.3 The mask, the alpha and non-finite colours

Code: [`maskSelects`](MatchGrade.cpp#L561-L575), [`renderMatched`](MatchGrade.cpp#L2403-L2445), [`gradePixel`](MatchGrade.cpp#L943-L962), [`gradeFrame`](MatchGrade.cpp#L985-L1012).

With Mask set to Alpha, a pixel is selected when its alpha is above 0; with Inverted Alpha, when
its alpha is 0 or below, so that a partly transparent pixel is selected by Alpha only. A NaN alpha
is selected by neither Alpha nor Inverted Alpha.
The same tests serve the analysis and the application, and both are binary: a selected pixel gets
the full grade, whatever its alpha. With Apply Grade to Masked Region on, only the selected pixels
are graded and the others pass unchanged; with it off, every pixel is graded. A Source converted
from other components (section 1) is masked with its own alpha, 1 for RGB. Colours are used as
stored, not divided by alpha, and the output is not premultiplied.

The output alpha is the Source's alpha on every pixel, graded or not, with either transform.

With the 3D LUT, a NaN or an infinite value in any channel of a Source colour gives NaN in all
three output channels: a trilinear lookup at a non-finite coordinate has no value, and a NaN
output keeps the bad input visible. With the CDL, each channel follows the formula of section 4.5
in floating point, so an infinite value gives an infinite value or NaN, depending on the terms.

### 4.4 Before any analysis

Code: [`isIdentity`](MatchGrade.cpp#L1571-L1604).

A node that has never been analysed, or whose stored analysis was refused (section 3), applies the
identity grade: the Matched output is the Source, alpha included. A failed or refused analysis
clears the stored analysis, so the node then renders the identity too, and the user sees the same
thing in all these cases, with the reason on the status line. A cancelled analysis keeps the
previous one.

### 4.5 The CDL render

Code: [`CDL::apply`](MatchGradeCore.cpp#L330-L352).

With Transform set to CDL, the render applies the four CDL terms instead of the table:

```math
z_c = s_c\,x_c + o_c,
\qquad
q_c = \begin{cases} z_c & \text{if } \gamma_r = \gamma_g = \gamma_b = 1 \\ \max(z_c, 0)^{\gamma_c} & \text{otherwise} \end{cases},
\qquad
y_c = Y + \sigma\,(q_c - Y),
```

with $s$, $o$, $\gamma$ the slope, offset and power, $\sigma$ the saturation and
$`Y = 0.2126\,q_r + 0.7152\,q_g + 0.0722\,q_b`$ the Rec. 709 luma of $q$. Negative values are
clamped at 0 before the power in every channel, a channel whose power is 1 included, unless all
three powers are exactly 1, in which case nothing is clamped; the output is clamped neither at 0
after the saturation nor at 1. This is the rule of the CDLTransform of
[OpenColorIO 2.6.0](#ref-ocio) under a version-1 configuration: `BuildCDLOp` in
`src/OpenColorIO/ops/cdl/CDLOp.cpp` builds the slope and offset, then one exponent op for the
three powers, then the saturation; `ExponentOpCPU::apply` in
`src/OpenColorIO/ops/exponent/ExponentOp.cpp` computes $\max(0, z)^{\gamma}$ in every channel; and
the exponent op is removed as an identity, its clamp with it, only when all three powers are 1.
An exported CDL therefore renders the same in an OCIOCDLTransform there (section 11). The ASC CDL
v1.2 specification itself could not be consulted. OpenColorIO's `CDL_ASC` style, which it
attributes to that specification, clamps to $[0, 1]$ before the power and after the saturation;
the plug-in does not use it, because it would clip every scene-linear value above 1. The
reference implementation differs in one case, where one channel's power is exactly 1 and another's
is not: it leaves that channel's negative values unclamped (section 13; the compatibility build
reproduces it). The CDL is applied in linear values, also after a log analysis. A fresh node's
CDL is the identity: slope 1, offset 0, power 1 and saturation 1.

## 5. Analysis of Match Graded Source

In Match Graded Source, the Target is a graded version of the same frames, so every pixel gives a
pair of colours, and the table is a regression of the Target colour on the Source colour. The
analysis collects the samples (5.1), sets the domain (5.2), splats the samples onto the nodes
(5.3), decides which nodes to trust (5.4) and fills the others (5.5).

### 5.1 The samples

Code: [`gradedSamples`](MatchGrade.cpp#L1665-L1711), [`addGradedSamples`](MatchGrade.cpp#L784-L821).

Source and Target pixels pair by their absolute coordinates; only the pixels where both clips have
data are paired. Clips of different formats are refused, with a status message, unless the
alignment applies, which it does whenever Scale or Translation is not the identity: the task needs
a pixel-to-pixel correspondence, which the alignment (section 10) provides by resampling the Target
onto the Source's grid. The usual alternative, a reformat of the Target upstream, works without the
alignment. The plug-in samples only the
Source's region of definition. A sample is left out when the mask does not select it (Source alpha
only; the Target's alpha is not read), or when its colour is non-finite in any channel of either
clip: one NaN or infinite pixel would otherwise turn the domain, or a node and through the fill the
whole table, into NaN.

### 5.2 The domain

Code: [`computeDomain`](MatchGradeCore.cpp#L83-L111).

The domain of each channel is the minimum and the maximum of the finite Source samples of the
reference frames, masked-out pixels included. With Apply Grade to Masked Region off, the grade
covers the whole image, so the table must cover every Source colour; a domain over the selected
pixels only would leave the others to the extrapolation. With the log pre-LUT, the domain is the
same extremes in code, through $C$. A constant channel gets a domain 0.002 wide around its value
$a$, in the pre-LUT's units: $[a - 0.001, a + 0.001]$ with the linear pre-LUT, and
$[C(a) - 0.001, C(a) + 0.001]$ in code with the log pre-LUT.

### 5.3 The splat

Code: [`splatCell, splatNode`](MatchGradeCore.cpp#L129-L154), [`analyzeGraded`](MatchGradeCore.cpp#L679-L774).

Each sample $s$, with Source colour $x_s$ and Target colour $t_s$, contributes to the 8 nodes of
its cell with its trilinear weights $\omega_{ijk}(x_s)$. A node's weight is the sum of these
contributions, and its value is its own position plus the weighted mean of the offsets between
Target and Source:

```math
w_{ijk} = \sum_s \omega_{ijk}(x_s),
\qquad
L_{ijk} = P_{ijk} + \frac{1}{w_{ijk}} \sum_s \omega_{ijk}(x_s)\,(t_s - x_s) .
```

The offset form is exact for a pure offset and, for a grade close to the identity, reduces the
bias that the spread of the samples around a node gives a plain mean. For a grade $t = Ax + b$
near the node, with $\bar x$ the weighted mean of the node's samples, a plain mean of the
Target colours errs by $A(\bar x - P)$, and the offset form by $(A - I)(\bar x - P)$. Nodes on the
faces of the domain, whose samples all lie on one side, keep a bias of that size.

With the log pre-LUT, all of this happens in code: the Source and Target samples, the positions,
the weights and the offsets. Target values below $-0.010915$ are then clamped to the code
$-1.0899$ like the Source's (section 3), so their offsets are understated. The sums are exact (in
double precision, accumulated per thread and added at the end), so the result does not depend on
the number of render threads.

### 5.4 The threshold

Code: [`trustThreshold`](MatchGradeCore.cpp#L486-L492).

A node is *trusted* when its weight is strictly greater than

```math
\tau = \mathrm{clamp}\bigl(2\lfloor N/n^3\rfloor,\ 10,\ 100\bigr),
```

twice the whole number of pixels per node, where $N$ is the pixel count of the Source's region of
definition on the first reference frame, masked-out pixels included. It is a density heuristic: a
node needs about twice the mean number of samples per node, and at least 10. On HD frames with
$n \le 32$ it sits at its cap of 100. The analysis stores $\tau$ (section 3), so that the CDL fit
(section 8) sees the same trusted nodes after a reload. When no node is trusted, the fill leaves
every node at its position and the grade is the identity.

### 5.5 The fill

Code: [`restrictTaps to fillOffsets`](MatchGradeCore.cpp#L509-L676).

Nodes that are not trusted, including those that no sample reaches, are filled from the trusted
*offsets* $\Delta_{ijk} = L_{ijk} - P_{ijk}$ by a pull-push pyramid, the hole-filling scheme of
[Gortler et al. 1996](#ref-gortler1996). Level 0 is the $n^3$ table, where a trusted node $i$ has
weight $w_i = 1$ and its offset $\Delta_i$, and every other node weight 0.

The *pull* builds the coarser levels. While a level has $m \gt 3$ nodes per axis, the next has
$\lfloor m/2\rfloor$, and its node $I$ gathers, along each axis, the finer nodes $2I - 1$, $2I$,
$2I + 1$ and $2I + 2$ with the taps $\tfrac13, 1, 1, \tfrac13$, nodes outside the grid left out.
With $\eta_{Ii}$ the product of the three axis taps, its weight and offset are

```math
W_I = \sum_i \eta_{Ii}\,\min(w_i, 1), \qquad
\Delta_I = \frac{1}{W_I}\sum_i \eta_{Ii}\,\min(w_i, 1)\,\Delta_i .
```

The *push* then fills each level from the next coarser one, from the top level down. Each node $i$
reads the coarser level at the cell-centred position $(i + \tfrac12)/2 - \tfrac12$, with linear taps
on the two coarse nodes around it along each axis, a tap outside the coarser grid being dropped.
With $K_I$ the coarser level's filled weights ($\min(W, 1)$ at the top), $\zeta_{iI}$ the product
of the axis taps and $a = \min(w_i, 1)$, the node becomes

```math
\tilde\Delta_i = \frac{\sum_I \zeta_{iI} K_I \Delta_I}{\sum_I \zeta_{iI} K_I}, \qquad
\Delta_i \leftarrow a\,\Delta_i + (1 - a)\,\tilde\Delta_i, \qquad
K_i = a + (1 - a)\sum_I \zeta_{iI} K_I .
```

A level-0 node whose $K$ is 0 keeps the identity. The diagram shows the two passes.

```mermaid
flowchart TB
  L0["level 0: n^3 table, w = 1 at trusted nodes"] -->|"pull: taps 1/3 1 1 1/3, min(w,1)"| L1["level 1: floor(n/2)^3"]
  L1 -->|pull| L2["... down to 3 or fewer nodes per axis"]
  L2 -->|"push: linear, dropped taps, weights K"| L1b["level 1 filled"]
  L1b -->|"push: offset = a own + (1-a) interpolated"| L0b["level 0 filled; K = 0 keeps the identity"]
```

Every step is a normalised weighted mean, so the fill is a convex combination of the trusted
offsets: it never invents a grade stronger than the data. A trusted node's offset spreads through
the coarse levels over most of the table: at $n = 32$, a single trusted corner node reaches
29,791 of the 32,768 nodes and a central one all of them. The halving $\lfloor m/2\rfloor$ can
leave the far side of a grid out of reach, though: at $n = 13$, a corner node reaches only the
343 nodes of indices 0 to 6. A node that lies within the support of no coarse node fed by a
trusted node keeps the identity.

![Figure 1: three heat maps of the red offset on one slice of a 13-cube table.](doc/fig1-fill.png)

**Figure 1.** The red offset $L - P$ on the middle blue slice of a $13^3$ log table (red index to
the right, green index upwards; grey is zero, full red $+0.2$ and full blue $-0.2$ in code). The
left panel is the table that the plug-in stored after a Match Graded Source analysis of a synthetic
graded pair; the middle panel fills the same table again from its trusted nodes (dark dots on this
slice; 166 in the whole table) with an independent copy of the fill of this section; the right
panel is their difference, at twice the scale, zero within $4\times 10^{-8}$. Only the bottom-left
node of the slice, out of reach of every trusted node, keeps the identity. The script
`doc/figures.py`, next to the figure, makes the pair, runs the analysis on hostDemo, writes the
table to a .csp file and draws the figure from it. On the table that the reference implementation
stored for the same pair, the same fill from the reference's trusted nodes gives the reference's
untrusted nodes within $6\times 10^{-6}$.

## 6. Match Different Clip

In Match Different Clip, the two clips share only their content, so no pixel pairs exist and only
their colour distributions can be matched. The method is the iterative distribution transfer of
[Pitié, Kokaram and Dahyot 2005](#ref-pitie2005), applied not to the pixels but to two weighted
node clouds. This section builds the clouds (6.1), converts them to the working space (6.2),
matches them along a sequence of bases (6.3, 6.4), and ends with the log pre-LUT (6.5) and the
behaviour of the iterations (6.6).

### 6.1 The two clouds

Code: [`differentSamples`](MatchGrade.cpp#L2066-L2113), [`splatWeights`](MatchGradeCore.cpp#L1732-L1759).

The selected Source samples are splatted onto the $n^3$ lattice over the Source's domain, which
gives the weights $W_S$ (section 5.3), and the selected Target samples are splatted the same way
onto their own lattice over the Target's domain, which gives $W_T$. Each cloud is its lattice's
node positions with these weights. Here the mask reads both clips' alpha. Samples that are
non-finite in any channel are left out, as in section 5.1.

Each domain is computed as in section 5.2, on its own clip: the minimum and maximum of the clip's
finite samples over its reference frames, masked-out pixels included, and a constant channel gets
a domain 0.002 wide around its value. The stored domain and weights are the Source's, and the
trust threshold $\tau$ is that of section 5.4, with $N$ the pixel count of the Source's region of
definition on its first reference frame; the CDL fit (section 8) uses the nodes whose $W_S$ exceeds
it.

### 6.2 The working spaces

Code: [`toWorkingSpace, fromWorkingSpace`](MatchGradeCore.cpp#L1765-L1811).

Both clouds are converted to the working space, and the moved Source nodes are converted back to
RGB once, after the last iteration: they are the table. RGB is the identity. YUV is
$(Y, 0.493(B - Y), 0.877(R - Y))$ with $`Y = 0.2989\,R + 0.5866\,G + 0.1145\,B`$. LAB is CIE
L\*a\*b\*, computed from linear RGB with the four-digit RGB-to-XYZ matrix of IEC 61966-2-1 and the
white $(X_n, Y_n, Z_n) = (0.950456, 1, 1.088754)$:

```math
\begin{pmatrix} X \\ Y \\ Z \end{pmatrix} =
\begin{pmatrix} 0.4124 & 0.3576 & 0.1805 \\ 0.2126 & 0.7152 & 0.0722 \\ 0.0193 & 0.1192 & 0.9505 \end{pmatrix}
\begin{pmatrix} R \\ G \\ B \end{pmatrix} .
```

With $t$ each of $X/X_n$, $Y/Y_n$ and $Z/Z_n$, $\varepsilon = 216/24389 = (6/29)^3$ and
$\kappa = 24389/27$, the forward conversion is the CIE one, with its linear branch for every
$t \le \varepsilon$, negative values included:

```math
f(t) = \begin{cases} t^{1/3} & \text{if } t \gt \varepsilon \\ (\kappa\,t + 16)/116 & \text{otherwise} \end{cases},
\qquad L^* = 116 f_Y - 16, \quad a^* = 500 (f_X - f_Y), \quad b^* = 200 (f_Y - f_Z).
```

The inverse is the standard CIE one, which takes $t = f^3$ when $f \gt 6/29$ and
$t = (116 f - 16)/\kappa$ otherwise, so that the round trip is exact; RGB is then the inverse
matrix applied to $(t_X X_n, t_Y Y_n, t_Z Z_n)$.

### 6.3 The 1D transfer and the iterations

Code: [`transfer1D`](MatchGradeCore.cpp#L1598-L1728), [`analyzeDifferent`](MatchGradeCore.cpp#L1896-L1978).

Iteration $k$ uses an orthonormal basis $E_k$, with $E_1 = I$, and matches the projections of the
two clouds on each of its three rows in 1D. A grid of $M = n$ points spans the joint range
$[d_0, d_1]$ of the nodes of positive weight of both clouds, with the step $(d_1 - d_0)/(M - 1)$;
a value $y$ has the grid coordinate $u = (y - d_0)(M - 1)/(d_1 - d_0)$. Each cloud is
tent-splatted onto the grid with its weights, and the inclusive cumulative sums of the two
histograms, normalised so that the last entry is 1 and accumulated in double precision, give the
distribution functions $F_S$ and $F_T$ at the grid points. The double sums keep the sparse tail of a
large clip's distribution, which float32 sums lose ([the companion document, section
2.11](MatchGrade-compat.md#211-the-histograms-of-the-1d-transfer)). At each grid point $j$, $f_j$ is the
leftmost grid coordinate where $F_T$, linear between grid points, reaches $F_S(j)$, a value
$10^{-10}$ below $F_S(j)$ counting as reaching it. The allowance matters where $F_S(j)$ equals the
value of a flat stretch of $F_T$, as when both clouds hold the same mass below a gap in their
colours: the leftmost inverse then jumps from one end of the stretch to the other, and without the
allowance the rounding of the sums (a fused multiply-add, the last bit of an input) would choose the
end, so that two compilers, or two inputs that differ by one unit in the last place, could give
tables that differ by several grid steps. With it, the left end is always chosen. The allowance is
far above the sums' rounding and far below any real difference between two values of $F$. A Source node
at grid coordinate $u$ moves to $`d_0 + f(u)\,(d_1 - d_0)/(M - 1)`$, where $f$ is the polyline
through the points $(j, f_j)$. Outside the joint range, which only zero-weight nodes reach (in RGB
from the second iteration on; in YUV and LAB already in the first, where zero-weight lattice
nodes can project beyond it), $f$ continues as a straight line through a half-bin identity anchor at
each end: below, the line through $(-\tfrac12, -\tfrac12)$ and $(0, f_0)$, extended; above, the
line through $(M - 1, f_{M-1})$ and $(M - \tfrac12, M - \tfrac12)$, extended. When the joint
range is a single value ($d_1 = d_0$, as with single-colour clips along that axis), the map along
that axis is the identity, a choice of the plug-in.

Each node $y$ then becomes $y + E_k^{\mathsf T} \delta$, where $\delta_j$ is the 1D map of the
$j$-th projection minus that projection. The moved Source nodes keep their weights $W_S$, and the
Target cloud stays as it is, without a new splat.

### 6.4 The bases

Code: [`basis`](MatchGradeCore.cpp#L1814-L1863), `MatchGradeBases.h`.

The bases are one fixed sequence, the same for every clip and every $n$. Each is a rotation
$`R = R_z(\theta_{k,z})\,R_x(\theta_{k,x})\,R_y(\theta_{k,y})`$, the product of the right-handed
rotations about the $z$, $x$ and $y$ axes. With $c = \cos\theta$ and $s = \sin\theta$ for
each one's angle, $R_z$ has the rows $(c, -s, 0)$, $(s, c, 0)$, $(0, 0, 1)$; $R_x$ the rows
$(1, 0, 0)$, $(0, c, -s)$, $(0, s, c)$; and $R_y$ the rows $(c, 0, s)$, $(0, 1, 0)$, $(-s, 0, c)$. Every
angle lies in $[0, \pi/4)$, which spreads the axes of successive iterations over directions close to,
but not on, the RGB axes. $E_k$ holds the rows of $R$ in a stored order: row $r$ of $R$ is row
$\pi_k(r)$ of $E_k$. The signs of the rows matter, because the leftmost inverse of section 6.3 is
not symmetric; their order does not change the result, since each row is matched on its own.

The plug-in ships $E_1$ to $E_{60}$ in the source file `MatchGrade/MatchGradeBases.h`, one entry per
$k$ in order: the three angles as multiples of $\pi/4$, $u_z$, $u_x$ and $u_y$ with
$\theta = \tfrac{\pi}{4}u$, written with `%.6f`, and the row order as the three indices
$\pi_k(0), \pi_k(1), \pi_k(2)$. $E_1$ is the identity: angles 0, order $(0, 1, 2)$. The entries were
fitted to the reference's Match Different Clip tables, iteration by iteration, and the matrices that
they give reproduce the fitted matrices within $1.1\times 10^{-6}$ in every coefficient; the row
order is kept so that the shipped bases are the fitted matrices, row for row. They are data, not
derived from a formula: the header is their only copy in the plug-in, and a test rebuilds each $E_k$
from it and checks that it is a rotation with rows permuted. For iteration 61 and beyond, the
plug-in draws the three angles itself, uniformly in $[0, \pi/4)$, with the rows in the order of $R$.
The generator is SplitMix64 ([Steele, Lea and Flood 2014](#ref-steele2014), in the form of [Vigna's
reference code](#ref-vigna2015)) started from the state 0, so that the draws are the same on every
platform and standard library. Each output adds `0x9e3779b97f4a7c15` to the 64-bit state $x$ and
returns $z$ mixed from it: $z \leftarrow (z \oplus (z \gg 30)) \cdot$ `0xbf58476d1ce4e5b9`, then
$z \leftarrow (z \oplus (z \gg 27)) \cdot$ `0x94d049bb133111eb`, then $z \oplus (z \gg 31)$, all
modulo $2^{64}$. The $m$-th output $X_m$ gives $u_m = \lfloor X_m / 2^{11} \rfloor \cdot 2^{-53}$ in
$[0, 1)$, and $E_{60+q}$ takes the angles $\theta_z = \tfrac{\pi}{4}u_{3q-2}$,
$\theta_x = \tfrac{\pi}{4}u_{3q-1}$ and $\theta_y = \tfrac{\pi}{4}u_{3q}$.

With 0 iterations the grade is the identity, and with 1 iteration in RGB it is three independent
per-channel maps.

### 6.5 The log pre-LUT

With the log pre-LUT, Match Different Clip runs in Cineon code from the start. Each clip's
samples $x$ are converted to $C(x)$ (section 3), and everything in sections 6.1 to 6.4 then
applies to these code values as it does to linear values: each clip's domain is the extremes of
its own codes, and a constant channel gets $[C(a) - 0.001, C(a) + 0.001]$ as in section 5.2; the
two lattices, the splats and their weights are in code; the working-space conversion takes the
code values as its RGB, so that YUV and LAB are computed from code values, not from linear ones;
and every 1D transfer, its grid and its joint range are in code. The moved Source nodes are the
table, stored in code with the log flag set like a Match Graded Source table, and they are applied
as in section 4.2. The CDL fit sees the linearised positions and values, as in section 8.

A sample at or below $-0.010915$, in either clip, has the code $-1.0899$. A clip with negative
pixels therefore gets a point mass at the bottom of its code domain, and the 1D transfers match it
like any other part of the distribution. Very small positive values spread over a wide range of
codes. That is the purpose of the log pre-LUT: it gives the dark values more of the lattice and of
the 1D grid. Outside the domain, the table is extended as in section 4.2.

With Pre LUT set to Auto Detect, the choice of section 7 is made from the Source alone, in this
task as in Match Graded Source; Match Different Clip (Pitié) follows its Working Space instead
(section 12.5).

### 6.6 What the iterations converge to

Code: [`identityDifferent`](MatchGradeCore.cpp#L1866-L1893).

More iterations do not converge to the true grade. In RGB, after 6 iterations a gain is 0.095 away
from the truth on the study's test grade, and a matrix that mixes the channels is still 0.26 away
after 20. The iteration count is a control over how much of the joint distribution, beyond the
marginals, is matched.

When the mask selects no Source or no Target sample, the analysis stores the identity table and
the status line says that the mask selects no pixel.

## 7. Auto Detect

Code: [`autoDetectScore, autoDetectLog`](MatchGradeCore.cpp#L358-L480).

With Pre LUT set to Auto Detect, the analysis chooses the linear or the log pre-LUT and stores the
choice in the log flag. In Match Graded Source and Match Different Clip, the choice depends on the
Source alone (the Target does not take part), through the per-pixel mean $\mu = (R + G + B)/3$
of the samples that make the domain (section 5.2): the finite Source samples of the reference
frames, pooled, masked-out pixels included; in Auto-analyze Per Frame mode, the frame's own
samples.

With $\mu_{\min}$ and $\mu_{\max}$ the extremes of $\mu$, $\tilde C(x) = \min(C(x), 1)$ the Cineon
code clamped at 1, $c_0 = \tilde C(\mu_{\min})$ and $c_1 = \tilde C(\mu_{\max})$, the grid has
$G = 1024$ points evenly spaced in clamped code, mapped back to linear values:

```math
c_j = c_0 + \frac{j}{G - 1}\,(c_1 - c_0), \qquad
g_0 = \mu_{\min}, \quad g_{G-1} = \mu_{\max}, \quad g_j = \mathrm{lin}(c_j) \ \text{for } 0 \lt j \lt G - 1 .
```

At each grid point, the plug-in compares the right-continuous empirical distribution function
$`F(g) = \#\{\mu \le g\}/\#\{\mu\}`$ with each shaper's normalised position: $t_{\mathrm{lin},j}$,
the position of $g_j$ normalised to $[0, 1]$ in linear values, and $t_{\mathrm{log},j}$, the same
in code:

```math
t_{\mathrm{lin},j} = \frac{g_j - \mu_{\min}}{\mu_{\max} - \mu_{\min}}, \qquad
t_{\mathrm{log},j} = \frac{c_j - c_0}{c_1 - c_0} = \frac{j}{G - 1}, \qquad
d = \frac{1}{G}\sum_j \bigl\lvert F(g_j) - t_{\mathrm{lin},j}\bigr\rvert - \frac{1}{G}\sum_j \bigl\lvert F(g_j) - t_{\mathrm{log},j}\bigr\rvert .
```

The choice is Logarithmic when $d \gt 0.047$: roughly, when the Source's distribution is closer to
uniform in code than in linear values. The threshold is the one that disagrees least with the
reference implementation on 449 recorded test Sources: 80 of them, for any threshold from 0.0469
to 0.0479, and within two more for any from 0.0467 to 0.0496. The reference does not decide on
this score, so no threshold agrees on every Source (section 13).

Three cases are Linear without a score: a Source whose per-pixel mean is constant
($\mu_{\max} = \mu_{\min}$); one whose extremes have the same clamped code ($c_1 = c_0$, when both
lie at or below $-0.010915$ or both at or above 13.52), where the score is undefined; and one whose
channels each take at most two values. Match Different Clip (Pitié) computes no score: Auto Detect
follows its Working Space (section 12.5).

## 8. The CDL fit

Code: [`fitChannel`](MatchGradeCore.cpp#L817-L956), [`fitCDL`](MatchGradeCore.cpp#L1212-L1405).

After each analysis, the CDL is fitted to the table, and Recalculate CDL fits it again with the
current locks. The data are the trusted nodes (section 5.4; in Match Different Clip, section 6.1),
each counted once, with its position $P_j$ and its value $V_j$ in linear values (with the log
pre-LUT, both linearised through $\mathrm{lin}$). The model is the CDL render of section 4.5, and
the fit is the plug-in's own design: it does not follow the reference's fit (section 13).

The fit alternates two stages, starting from slope 1, offset 0, power 1 and saturation 1 for the
free terms; a locked term keeps its value throughout. Let $Y(v)$ be the Rec. 709 luma of a colour
$v$, $\chi(v)$ its chroma, the colour minus its luma in every channel, and $Q_j$ the slope, offset and
power applied to $P_j$. The *saturation stage* sets the free saturation to its least-squares value
for the current slope, offset and power, clamped to $[0.1, 10]$:

```math
\sigma = \mathrm{clamp}\Bigl(\frac{\sum_j \bigl\langle \chi(Q_j),\ V_j - Y(Q_j)\,(1, 1, 1)\bigr\rangle}{\sum_j \lVert \chi(Q_j)\rVert^2},\ 0.1,\ 10\Bigr),
```

with $\sigma = 1$ when the denominator is 0 (grey positions). The *slope, offset and power stage*
removes that saturation from the data, $`V'_j = Y(V_j)\,(1, 1, 1) + \chi(V_j)/\sigma`$, and fits
each channel on its own; a saturation locked at a value whose magnitude is below 0.1 (zero or
negative included) is not removed, $`V'_j = V_j`$, since dividing by it would amplify the data's
chroma without bound. The free terms of channel $c$ minimise
$`\sum_j \bigl(q_c(P_{j,c}) - V'_{j,c}\bigr)^2`$ by Levenberg–Marquardt in double precision with
the analytic derivatives, with $q_c$ the power stage of section 4.5 in a clamp state that is fixed
once per fit: the model leaves $z_c$ unclamped, $q_c = z_c$, only when the power term is locked with
all three values exactly 1, and otherwise uses $\max(z_c, 0)^{\gamma_c}$ in every channel
throughout, a power of 1 included. A fixed state keeps the channels' fits independent and the cost
continuous from one round to the next, which a state that followed the current powers would not:
every free power starts at 1, so the state would flip as soon as one of them moved. In the clamped
state, where $z_c \le 0$, the derivatives with respect to the slope, the offset and the power are
all 0. The damping starts at $10^{-3}$ and multiplies the diagonal of the normal equations
(Marquardt's scaling); it is divided by 10 after an accepted step, down to $10^{-12}$, and multiplied by 10
after a rejected one, and the channel's solver stops when it exceeds $10^{16}$. Each trial step is projected
onto $[0.1, 10]$ in the power before its cost is evaluated.
Each channel's solver stops when an accepted step lowers its cost by less than $10^{-14}$ of it, or
after 100 iterations. The two stages alternate, saturation first, until the
total squared error of the render over the trusted nodes drops by less than $10^{-12}$ of itself
between rounds, or for at most 50 rounds. The saturation stage, that total error and `cdlError` use
the render of section 4.5 with the current terms. In the one case where free powers converge to
exactly 1 in all three channels, that render is unclamped while the fit's model was clamped; the
fit keeps its result, and `cdlError` reports the render's error. The same happens in the first
round, before any power has moved, whenever every power, free or locked, is 1: the first
saturation stage then uses the unclamped render while the model is clamped.

The bounds on the power and the saturation and the finite iteration counts keep every term finite,
which matters in LAB, where Match Different Clip can leave tables that a CDL fits badly. The fit
runs on every channel whenever a node is trusted: it has no shortcut that returns the start values.
When no node is trusted, the free terms take the start values and `cdlError` is 0.

`cdlError` is the per-channel root-mean-square difference between the fitted CDL, applied to the
node positions, and the node values, over the same trusted nodes, in linear values.

A CDL is a limited model, and on real grades the 3D LUT is usually the better transform; the
fitted CDL exists for export and for simple grades.

## 9. Reference frames and Auto-analyze Per Frame

Code: [`parseFrames, formatFrames`](MatchGrade.cpp#L425-L457), [`perFrameLut`](MatchGrade.cpp#L2223-L2278).

With several reference frames, the samples of every frame are pooled: the weights add, and the
domain spans every frame. The threshold's $N$ is the pixel count of the Source's region of
definition on the first reference frame (section 5.4). In
Match Different Clip, the Source and the Target may have different sets of reference frames, and
each set pools.

In Auto-analyze Per Frame mode, each rendered frame is analysed on its own, with its own Auto
Detect choice, and the result is not stored. The frame is analysed at the render scale, so at a
proxy scale $N$, the threshold and the trusted nodes are those of the smaller image. Per-frame mode ignores Transform = CDL and renders the
table: a grade that changes on every frame cannot be exported, and the CDL belongs to the
reference-frame workflow.

## 10. Align Target to Source

Code: [`alignImages`](MatchGradeAlign.cpp#L1185-L1511), [`alignTarget`](MatchGrade.cpp#L1828-L1871).

In Match Graded Source, the Target must correspond pixel to pixel with the Source, but a graded
copy is often slightly moved or resized. Align Target to Source estimates a scale per axis
$s = (s_x, s_y)$ and a translation $t = (t_x, t_y)$ such that the Target pixel at $p$ shows the
Source content at $`s\,p + t`$ (products per axis), in pixel coordinates: $x$ to the right, $y$ up,
pixel centres at $i + \tfrac12$, each clip in its own pixel grid, so that a pixel aspect ratio
needs no special case. The plug-in applies the result internally: at each Source pixel centre $q$,
the analysis reads the Target at $(q - t)/s$, inside an optional crop. Scale and Translation are
parameters, filled by the Align Target to Source button and editable by hand; they default to
$(1, 1)$ and $(0, 0)$. The alignment applies whenever they differ from these, and the two clips may
then have different formats (section 5.1). Translation is stored in the host's canonical
coordinates, so that it does not depend on the render scale: its $x$ is the pixel translation
$t_x$ times the Source's pixel aspect ratio, and its $y$ is $t_y$.

The estimate works on the two images' Rec. 709 luma, box-averaged by the integer
$\lceil \max(\text{widths}, \text{heights})/1024\rceil$, trimmed to their content (rows and columns
whose range is at most $10^{-3}$ of the image's 1st-to-99th-percentile range are removed from the
outside: letterbox bars and borders), and replaced by its rank, so that any increasing grade leaves
it unchanged. A Fourier–Mellin phase correlation of the magnitude spectra on a log-log map
([Reddy and Chatterji 1996](#ref-reddy1996)), searched over $\lvert \ln s \rvert \le \ln 2$, gives
candidate scales per axis; for each, an ordinary phase correlation gives candidate translations.
The best candidate, scored by zero-mean normalised cross-correlation (ZNCC), is refined by a robust
Gauss–Newton fit (Huber weights), which also absorbs a smooth tone difference between the two rank
images through a cubic polynomial. The result is applied only when every test of a confidence
check passes:

| Test | Passes when |
|---|---|
| the images match after alignment | the final ZNCC is at least 0.5 |
| the content fixes all four unknowns (a single blob does not fix the scale) | the condition number of the geometric part of the last Gauss–Newton step, with the scales expressed as displacements at the content's half width and half height, is at most 1500 |
| the estimate is certain | the largest standard deviation of the mapped content corners, from the last step's covariance with a residual variance of at least $0.01^2$, is at most 0.1 pixel |
| the correlation peak is distinct | its peak-to-sidelobe ratio (the peak minus the mean, over the standard deviation, of the surface outside an $11 \times 11$ neighbourhood) is at least 8 |
| no other candidate matches as well (a repeated pattern) | no refined alternative more than 1 pixel away, on at least 70 % of the overlap, has $`1 - z_{\mathrm{alt}} \le 1.5\,(1 - z) + 0.01`$, with $z$ the ZNCC |
| no rotation | an affine refinement finds a rotation of at most 0.5° |
| the scales are plausible | both lie in $[0.5, 2]$ |
| the overlap is large enough | the crop is at least $16 \times 16$ pixels and covers at least 20 % of the smaller content area |

The button estimates on the current frame: the Source and the Target at the frame the host shows,
at render scale 1. A non-finite luma counts as 0. On success the status line reads "Aligned: Scale
$s_x$, $s_y$, Translation $t_x$, $t_y$.", with the canonical Translation, and adds that a new
analysis is needed when one is stored. Otherwise it reads "Align Target to Source failed:" followed
by the tests that failed, and the parameters keep their values; the plug-in never writes a silent
identity. A refinement that fails for want of overlap, or because the scaled Target leaves no
overlap, reports "the overlap is too small", and a singular system "the estimate is uncertain". Crop Target restricts the analysis to the overlap of the
two pictures, inset by the 2-pixel support of the Keys cubic filter ($a = -0.5$,
[Keys 1981](#ref-keys1981)) that resamples the Target, rounded inwards to whole Source pixels.
[The alignment, step by step](#appendix-the-alignment-step-by-step) specifies every step, with the
windows, the map sizes, the candidates and the refinement's schedule.

Crop Target, in the analysis, in Auto-analyze Per Frame and with Show Aligned Target, uses the
Target's content box of the appendix's step 2, or the Target's bounds when it has no detail.

Show Aligned Target outputs the Target as the analysis sees it, transformed onto the Source's
format and grid with the same filter, so that a wipe against the Source shows any misalignment.
Output set to Source or Target takes precedence over it, and it replaces the Matched output. It
is black with alpha 0 where the filter's $4 \times 4$ support leaves the Target's region of
definition, with or without the crop, and also outside the crop when Crop Target is on.

On 71 synthetic test cases, the alignment applies 61, with a median error of 0.0017 pixel and a
worst of 0.080, and refuses the other 10 with their reason (a repeated pattern, a rotation, an
unrelated or empty image, content that fixes no scale); on 40 warped real plates, it aligns all 40
within 0.091 pixel.

## 11. Export and import

Code: [`writeCsp, writeCube, writeCdl`](MatchGradeExport.cpp#L375-L529), [`readCsp`](MatchGradeExport.cpp#L532-L699).

As files, the plug-in writes the 3D LUT as a `.csp` and optionally a `.cube`, and the CDL as an ASC
`.cc` ColorCorrection, optionally `.ccc` or `.cdl`, all plain text written without an OpenColorIO
dependency. The `.csp` follows the reader of [OpenColorIO 2.6.0](#ref-ocio)
(`src/OpenColorIO/fileformats/FileFormatCSP.cpp`): the lines `CSPLUTV100` and `3D`, a
`BEGIN METADATA` / `END METADATA` block (always written, since the reader needs its end), a pre-LUT
per channel, the cube size, and $n^3$ lines of output values with red varying fastest. Every
number is written with `%.9g`, which a float32 value survives exactly. The node values are written
linearised. A linear grade gets a two-point pre-LUT from the domain's ends to 0
and 1; a log grade gets a pre-LUT that is linear within each cell (16 points per cell), because
the reader joins the pre-LUT's points with a cubic spline, which would bend between nodes. The file
must be read with Linear interpolation. Outside the domain, the reader clamps where the plug-in
extends (section 4.1), so colours beyond the Source's range differ.

The metadata block carries what the `.csp` itself cannot, as printable ASCII lines with no blank
line and no leading space: a title line, then `MatchGrade.<key>: <value>` lines for the format
version (`format: 1`), the cube size (`lut.size`), the pre-LUT (`lut.prelut: linear` or `log`), the
domain (`domain.min`, `domain.max`, in code for a log grade, written with `%.17g`), the threshold
(`threshold`), and the weights: their order (`weights.order: r-fastest`), encoding
(`weights.encoding: base64-f32le`), count (`weights.count`) and the CRC-32 of section 3 over their
decoded bytes (`weights.crc32`, eight hexadecimal digits), followed by the base64 of the
little-endian float32 weights, wrapped at 76 columns, between the lines `MatchGrade.weights.begin`
and `MatchGrade.weights.end`. Other readers keep or skip the block as free text, and the layout
meets their constraints: the title comes first, since some readers take the first line as the
LUT's name; no line is blank and none has leading or trailing whitespace, since readers drop blank
lines and trim the others; every line is printable ASCII (0x20 to 0x7E) ending in `\n`; no line,
trimmed and upper-cased, starts with `BEGIN METADATA` or `END METADATA`, since the reader of
[OpenColorIO 2.6.0](#ref-ocio) ends the block on any line that starts with the latter, in any
case; a free-text value has its newlines replaced by spaces; and the closing `END METADATA` is
always written, since that reader does not stop at the end of the file without it. A reader of
the block ignores the keys it does not know and uses the weights only when their count and their
CRC-32 match.

An Import control reads a `.csp` back. One written by the plug-in restores the weights, the domain
and the threshold exactly, and the node values within float32 rounding (a log grade's values pass
through the linear conversion and back). A file without the plug-in's weights (another tool's, or
the plug-in's with a bad count or CRC) loads with every node weight 1 and the threshold 0, the
convention of the Pitié bake (section 12.5), so that the CDL fit uses every node; Analyze Reference
Frames replaces it. The plug-in's own keys (format 1, a `lut.size` equal to the cube's, the
pre-LUT, the domain, the threshold) are still used when only the weights are bad. A pre-LUT of more
than two points is joined linearly, not with the reader's spline, and resampled onto an evenly
spaced linear grid of the file's cube size over the pre-LUT's input range, with a warning; a
two-point pre-LUT whose outputs are not 0 and 1 gives the domain where it reaches 0 and 1. An
import sets Pre LUT Used and refits the CDL, as an analysis does, and carries no Pitié transport
(section 12.6). A failed import, an unreadable file, one that is not a 3D `.csp` or a malformed
body, leaves the stored analysis as it was and gives the reason on the status line. Import stays
visible in Auto-analyze Per Frame, which hides only the export controls (section 1.1).

A `.cube` file has no per-channel pre-LUT. A linear grade is written as it is, with the domain as
`DOMAIN_MIN` and `DOMAIN_MAX`; a log grade is resampled, through the application of section 4.2,
onto an $n^3$ grid evenly spaced in linear values over the domain, with a status warning that the
dark values lose precision. The `.csp` is the exact export of a linear grade: OpenColorIO 2.6.0
reads it, with Linear interpolation, within $4.2\times 10^{-7}$ of the plug-in's application inside
the domain, and the linear `.cube` likewise. A log grade's `.csp` is exact for the plug-in's own
import, but OpenColorIO's CSP reader joins the pre-LUT's points with a Hermite spline, which bends
at the joints of the 16 points per cell, and resamples the pre-LUT onto 65536 even samples
(`NUM_PRELUT_SAMPLES` in `FileFormatCSP.cpp`), which drops the darkest cells, about $10^{-6}$ wide.
On an identity log table over $[0, 4]$, the reader's error is $8.4\times 10^{-3}$ at $n = 8$,
$2.1\times 10^{-3}$ at $n = 17$ and $6.1\times 10^{-4}$ at $n = 32$, and it shrinks as the inverse
of the points per cell; the ctest `functional_matchgrade_core` checks these three figures (section
14.1).

The export file's base name is the `.csp` title line, the `.cube` `TITLE` and the CDL's id; numbers
are written and read in the C locale. An Export File whose extension does not match Transform, or
has none, writes nothing, and the status line names the extensions that Transform takes.

The CDL files are ASC CDL XML, with every number written with `%.9g`. A `.cc` holds one
`<ColorCorrection id="…">` element, whose id is the export file's base name, with a `<SOPNode>`
holding `<Slope>`, `<Offset>` and `<Power>` (three numbers each, red, green, blue) and a `<SatNode>`
holding `<Saturation>`. A `.ccc` wraps that element in a `<ColorCorrectionCollection>`, and a `.cdl`
in a `<ColorDecision>` inside a `<ColorDecisionList>`; the root element carries
`xmlns="urn:ASC:CDL:v1.01"`. These are the nestings that the readers of
[OpenColorIO 2.6.0](#ref-ocio) accept (`fileformats/FileFormatCC.cpp`, `FileFormatCCC.cpp`,
`FileFormatCDL.cpp` and `cdl/CDLParser.cpp`). A `.cc` file of this form, read by an OCIO
FileTransform, reproduces the CDL render within $2.1\times 10^{-7}$ under a version-1
configuration and within $7.1\times 10^{-6}$ under version 2 where $s x + o \ge 0$, on the CDL of
the ctest `functional_matchgrade_core`, whose powers (0.53, 0.49, 0.38) include no exact 1; the
figures cover that CDL only.

An OpenFX plug-in cannot create nodes, so the OCIO nodes that apply an exported grade are made by
hand in the host: in Natron, an OCIOFileTransform node whose File is the exported file (with its
Interpolation at Linear, the default), or an OCIOCDLTransform node with Read from file checked and
its File set to the `.cc` or `.ccc` file, or with the CDL's numbers typed in. For a `.ccc`, its
CCC Id can stay empty, which takes the file's first correction, the only one that the plug-in
writes, or be the export file's base name, that correction's id. The exported `.cc`, applied by an
OCIOCDLTransform with a version-1 configuration, renders the same as the plug-in's CDL, whatever
the powers, since both follow the rule of section 4.5. Under a version-2 configuration,
OpenColorIO 2.6.0 applies the transform's own style, by default `CDL_NO_CLAMP`, which leaves
negative values unchanged by the power, so those pixels differ.

## 12. Match Different Clip (Pitié)

The third task, Match Different Clip (Pitié), solves the problem of section 6, giving the Source the
colour distribution of a different Target clip, with the method as its authors published it rather
than as the reference implementation's Match Different Clip runs it. Where section 6 moves two
weighted lattice clouds along a fixed table of bases on a grid of $n$ points, this Task moves the
pixels themselves, on 300 bins per axis, along the authors' optimised rotations, with a relaxation,
an optional regraining, and a choice between a 3D LUT and an exact per-pixel transfer. It is the
iterative distribution transfer (IDT) of [Pitié, Kokaram and Dahyot 2005](#ref-pitie2005), with the
rotations, the relaxation and the regraining of [Pitié, Kokaram and Dahyot 2007](#ref-pitie2007), as
the authors' MATLAB code computes them ([colour-transfer](#ref-colourtransfer): `pdf_transfer.m`,
`colour_transfer_IDT.m`, `generate_rotations.m`, `regrain.m`), with one correction (section 12.2)
and with what a plug-in needs around it: sample weights, an extension outside the data range, a
seeded generator, a working space for scene-linear plates, and the bake into the table of section 3.
No part of it follows the reference implementation. The plug-in's source for the task is the
header `MatchGrade/pitie.h`, which holds the transfer, the rotation table, the bake and the
regraining. It is a port of the authors' code, which F. Pitié has allowed openfx-misc to use under
GPL-2.0 or any later version; `pitie.h` is licensed GPL-2.0-or-later, like the rest of openfx-misc,
and credits him, and MatchGrade is built into the `Misc.ofx` bundle with openfx-misc's other
plug-ins. A build with `OFX_LICENSE=COMMERCIAL` leaves the task out, as it leaves out FFTW: its
Task menu has no Pitié entry, and the task's parameters are hidden.

A readable Python implementation of the method is part of the plug-in's sources, in
`MatchGrade/tests/pitie.py`: the NumPy code that `pitie.h` is tested against (section 14), under
the same licence. Its functions compute every step of this section that defines a number, and the
subsections below name them; the stored tail of section 12.5 and the sRGB conversions around the
regraining in section 12.7 are only in `pitie.h`. This section is complete without the code: every
rule that the plug-in follows is stated here, and the code only shows one way to compute it.

This section describes the samples (12.1), the 1D transfer (12.2), the iterations and the rotations
(12.3), the working space (12.4), the stored analysis and the bake (12.5), the application (12.6)
and the regraining (12.7). The task's own parameters, shown only when it is selected, are listed in
the appendix; the reference frames, Mask, Apply Grade to Masked Region, Output, Transform, Pre LUT,
LUT Resolution and the exports are shared with the other tasks.

### 12.1 The samples

Code: [`pitieSamples`](MatchGradePitie.cpp#L83-L97), [`subsetIndices`](pitie.h#L554-L573).

The Source samples are the pixels of the Source reference frames that the mask selects (the Source
alpha, as in section 6.1), and the Target samples those of the Target reference frames that the
Target alpha selects; samples that are non-finite in any channel are left out, and each sample has
the weight 1. Each input contributes at most $2^{18}$ samples, a single frame included: when its
selected pixels, pooled over its reference frames, are more, the analysis keeps a fixed
pseudo-random subset of $2^{18}$ of them, which bounds the memory and the time whatever the frame
size and the number of frames. The subset is the first $2^{18}$ entries of a partial Fisher–Yates
shuffle of the sample indices, in a fixed order that depends neither on the tiling nor on the
threads: the reference frames in increasing frame number, each from its bottom row to its top row
and each row from left to right. The shuffle is driven by the SplitMix64 generator of section 6.4
started from the state 0 for the Source and from the state 1 for the Target: step $m$ swaps entry
$m$ with entry $`m + \lfloor u\,(K - m) \rfloor`$, with $K$ the sample count and $u$ the generator's
next output mapped to $[0, 1)$ as in section 6.4. The subset is thus the same on every run and every
platform; the shuffle and its two seeds are the plug-in's choices. On a 2K frame per input, a random
subset of this size is within 0.4 of an 8-bit sRGB code value of the transfer fitted on every pixel.
In `pitie.py`, `subset_indices` computes the subset (`subsetIndices` in `pitie.h`). When the mask
selects no Source or no Target sample, the analysis stores the identity table and the status line
says so, as in section 6.

The domain stored for the table is that of section 6.1: the Source's per-channel range over its
finite samples, masked-out pixels included and before any subsetting, in the pre-LUT's units, with
a constant channel 0.002 wide around its value. In `pitie.py`, `source_domain` computes it.

### 12.2 The 1D transfer

Code: [`pdfTransfer1D`](pitie.h#L372-L409).

One iteration projects every sample on $K_{\mathrm{ax}}$ axes $r_1, \dots, r_{K_{\mathrm{ax}}}$ (the
rows of a matrix $R$, $K_{\mathrm{ax}} = 3$ or 6) and builds, for each axis, a 1D map $g_p$ that
takes the distribution of the projected Source samples to that of the projected Target samples. On
axis $p$, the range is $[d_0, d_1] = [\min - \epsilon_{\mathrm r}, \max + \epsilon_{\mathrm r}]$,
with the minimum and the maximum taken over every Source sample and every Target sample of positive
weight, and $\epsilon_{\mathrm r} = 2^{-52}$. The $N_{\mathrm b}$ bin centres (Bins, 300 by default)
are $u_k = d_0 + \tfrac{k}{N_{\mathrm b} - 1}(d_1 - d_0)$ for $k = 0, \dots, N_{\mathrm b} - 1$, and
the bin edges the midpoints $e_k = u_k + (u_{k+1} - u_k)/2$ for $k = 0, \dots, N_{\mathrm b} - 2$. A
projected value $v$ falls in the bin whose index is the number of edges strictly below it, so a
value on an edge goes to the lower bin. The histograms $h^S_k$ and $h^T_k$ add the weights of the
samples in each bin, and with the damping $\eta = 10^{-6}$, in units of a sample's weight,

```math
F^S_k = \frac{\sum_{l \le k} (h^S_l + \eta)}{\sum_{l < N_{\mathrm b}} (h^S_l + \eta)},
\qquad
F^T_k = \frac{\sum_{l \le k} (h^T_l + \eta)}{\sum_{l < N_{\mathrm b}} (h^T_l + \eta)} .
```

The map in bin coordinates is $f_k = 0$ where $F^S_k \le F^T_0$, $f_k = N_{\mathrm b} - 1$ where
$F^S_k \ge F^T_{N_{\mathrm b}-1}$, and otherwise $f_k = j + (F^S_k - F^T_j)/(F^T_{j+1} - F^T_j)$,
with $j$ the last index for which $F^T_j \le F^S_k$. A projected value moves to

```math
g_p(v) = d_0 + \frac{\tilde f(\bar v)}{N_{\mathrm b} - 1}\,(d_1 - d_0) + (v - \bar v),
\qquad \bar v = \mathrm{clamp}(v, d_0, d_1),
```

with $\tilde f$ the piecewise-linear interpolation of the points $(u_k, f_k)$. Inside the range this
is the published map; outside it, where the published code returns NaN, the value moves by the map's
offset at the nearer end, a translation, which keeps every colour finite. The published
`pdf_transfer.m` subtracts 1 from bin coordinates that are already 0-based, so that every projection
moves one bin, $(d_1 - d_0)/(N_{\mathrm b} - 1)$, too low: with identical Source and Target, ten
published iterations shift the colours by up to $6\times 10^{-3}$ instead of leaving them alone. The
plug-in does not subtract it. That offset is a defect of the published code, not a behaviour of the
reference implementation, so no build reproduces it; the tests of section 14 reproduce it only to
compare the transfer with the published code. In `pitie.py`, `pdf_transfer1d` computes the map $f$,
`Step` applies it, and `idt` runs the iterations, with `matlab_offset=True` for the published
offset.

### 12.3 The iterations and the rotations

Code: [`makeRotations`](pitie.h#L324-L367), [`idt`](pitie.h#L421-L532).

Each iteration moves every Source sample $x$ by the displacements of all its axes at once,

```math
x \leftarrow x + \rho\, R^{+} \bigl( g_p(r_p \cdot x) - r_p \cdot x \bigr)_{p = 1, \dots, K_{\mathrm{ax}}},
\qquad R^{+} = (R^{\mathsf T} R)^{-1} R^{\mathsf T},
```

with $\rho$ the Relaxation (1 by default, in $[0, 1]$): every $g_p$ of an iteration is built from
the samples as they were at its start. With three orthonormal axes, $R^{+} = R^{\mathsf T}$; with
six, $R^{+}$ is the least-squares inverse, as MATLAB's `R \ X` computes it. The Target samples do
not move. The transport, the function that the task applies, is the sequence of the iterations'
axes, ranges, bin centres and maps $f$, and Iterations of them (10 by default); 0 iterations or a
relaxation of 0 give the identity.

Rotations chooses the axes. **Optimised**, the default, takes iteration $k$'s three axes from row
$k$ of a table of 50 orthonormal bases shipped in `pitie.h`, so at most 50 iterations: the table is
the sequence of `generate_rotations.m` ([Pitié et al. 2007](#ref-pitie2007), section 4), whose first
basis is the identity and each next one minimises, over all the axes $a$ of the previous bases, the
potential

```math
\Phi(E) = \sum_{e \in E} \sum_{a} \Bigl( \frac{1}{1 + \lVert a - e \rVert^2} + \frac{1}{1 + \lVert a + e \rVert^2} \Bigr),
```

the best of ten Nelder–Mead searches ([Lagarias et al. 1998](#ref-lagarias1998), as MATLAB's
`fminsearch` documents it, with a tolerance of $10^{-10}$ on the parameters) over the six angles of
the basis, started from angles drawn uniformly between $-\pi/2$ and $\pi/2$ by SplitMix64 from the
state 0.
Its second basis is, up to the signs and the order of its rows, the matrix $B_6$ below. The table is
data: it was computed once (about 9 s) and is shipped as 50 rows of nine float64, axes as rows.
The sequence is deterministic and needs fewer iterations than random axes: on scene-linear plates
with a known grade, 3 optimised iterations come within 0.7 of an 8-bit code value of 10.

**Random** takes six axes per iteration, as `colour_transfer_IDT.m` does, at about twice the cost:
iteration 1 uses the three RGB axes and the rows of

```math
B_6 = \frac{1}{3}\begin{pmatrix} 2 & 2 & -1 \\ 2 & -1 & 2 \\ -1 & 2 & 2 \end{pmatrix},
```

so $`R_1 = [I;\ B_6]`$, and iteration $k \ge 2$ uses $`R_k = R_1\,Q_k`$, with $Q_k$ the Gram–Schmidt
orthonormalisation, row by row, of a $3 \times 3$ matrix of standard normal draws filled row by row.
The draws come from SplitMix64 started from the state Seed (0 by default): each normal is
$`\sqrt{-2 \ln u_1}\,\cos(2\pi u_2)`$ from two outputs mapped to $(0, 1]$ as
$(\lfloor X / 2^{11} \rfloor + 1)\cdot 2^{-53}$. MATLAB's own random stream cannot be reproduced
outside MATLAB, so neither sequence is MATLAB's draw for draw; both are the same on every platform.
In `pitie.py`, `generate_rotations` makes the optimised table and `random_rotations` the random
sequence.

### 12.4 The working space

Code: [`encode`](pitie.h#L606-L617).

The published code assumes display values in $[0, 1]$. On scene-linear plates it breaks in two ways:
a range that reaches about 2 or more makes $\max + \epsilon_{\mathrm r}$ round back to $\max$, so a
sample can fall outside the last bin centre, and 300 bins over a range of about 15 put the shadows
into two or three bins. Working Space therefore chooses the encoding that the transfer runs on:
**ACEScct**, the default, or **Linear**, which runs on the values as they are and reproduces the
published method on display-referred clips. ACEScct ([Academy S-2016-001](#ref-acescct)) is defined
for every real value:

```math
\mathrm{cct}(x) = \begin{cases} 10.5402377416545\,x + 0.0729055341958355 & x \le 2^{-7} \\ (\log_2 x + 9.72)/17.52 & x > 2^{-7} \end{cases},
\qquad
\mathrm{cct}^{-1}(y) = \begin{cases} (y - 0.0729055341958355)/10.5402377416545 & y \le 0.155251141552511 \\ \min\bigl(2^{17.52\,y - 9.72},\ 65504\bigr) & \text{otherwise,} \end{cases}
```

The cap at 65504, the largest half-float value, is that of S-2016-001. The analysis encodes every
sample with $\mathrm{cct}$ before the iterations, and the transport is applied to encoded colours
and decoded with $\mathrm{cct}^{-1}$. On Tears of Steel plates with a known grade, ACEScct lowers
the exact transfer's error from 3 to 9 code values to 0.4 to 4.1. In `pitie.py`, `encode` and
`decode` compute $\mathrm{cct}$ and $\mathrm{cct}^{-1}$, and `idt_space` runs the transfer in a
working space.

### 12.5 The stored analysis and the bake

Code: [`bakeLut`](pitie.h#L643-L684), [`encodeTransport, PitieTransport::decode`](MatchGradePitie.cpp#L102-L193).

The task writes the block of section 3 with the trust threshold 0 and every node weight 1, so that
the CDL fit of section 8 uses every node of the baked table; the bake replaces the splat and the
fill. Its node values come from the transport: node $(i, j, k)$ sits at the position of section 4.1
or 4.2 in each channel, $\ell_c + t_i(h_c - \ell_c)$ with the linear pre-LUT and
$\mathrm{lin}\bigl(\ell_c + t_i(h_c - \ell_c)\bigr)$ with the domain in code with the log pre-LUT,
where $t_i = i/(n - 1)$ and $t_{n-1} = 1$ exactly; the position is encoded to the working space,
moved through every iteration, decoded, and stored, through $C$ with the log pre-LUT. Nodes outside
an axis's range, as the corners of the domain usually are, move by the translation of section
12.2. With Pre LUT on Auto Detect, the task bakes with the log pre-LUT when the working space is
ACEScct and, a plug-in choice, with the linear pre-LUT when it is Linear, without the score of
section 7: on
scene-linear plates the log pre-LUT costs 0.1 to 2.3 code values against the exact transfer, while
the linear pre-LUT leaves errors of up to 47.

After the CRC-32 that ends the block of section 3, the task appends the transport, so that Apply
Exact and a later bake at another resolution need no new analysis; the length check of section 3
then accepts this tail, which a block written by the other Tasks does not have, and its own CRC-32
covers it. Bit 1 of the flags says that the tail follows. The tail, little-endian like the rest, is
the working space (uint32: 0 Linear, 1 ACEScct) and the iteration count (uint32), then per iteration
$K_{\mathrm{ax}}$ and $N_{\mathrm b}$ (uint32 each), $\rho$ (float64), the $3K_{\mathrm{ax}}$ axis
coefficients, axes as rows (float64), the $K_{\mathrm{ax}}$ values $d_0$ and the $K_{\mathrm{ax}}$
values $d_1$ (float64), and the $K_{\mathrm{ax}} N_{\mathrm b}$ map values $f$, axis by axis
(float64), and finally a CRC-32 of the tail. The bin centres and $R^{+}$ are recomputed from these
when the block is read. With the defaults, the tail is about 73 KB. A tail that the length check
accepts but that does not decode, with $K_{\mathrm{ax}} \gt 6$, a non-finite value, $d_1 \le d_0$ or
a singular $R$, refuses the block with the message of section 3. In `pitie.py`, `bake_lut` bakes
the transport into the table.

After an analysis, the status line gives the task, the pre-LUT and the LUT Resolution, as in the
other tasks, and counts every node as trusted, since every node of the bake has the weight 1. An
analysis that the transfer refuses (a parameter it cannot use) clears the stored analysis, and a
cancelled one keeps the previous analysis, as in the other tasks (section 4.4).

### 12.6 The application

Code: [`PitieTransport::apply`](MatchGradePitie.cpp#L196-L211).

Apply, Regrain and Smoothness act only while Task is Match Different Clip (Pitié), the only task
whose panel shows them. Apply chooses how a Source colour is graded with Transform set to 3D LUT.
**3D LUT**, the default,
applies the baked table exactly as the other Tasks do (section 4), with its extension outside the
domain, and is what the `.csp` and `.cube` exports write. **Exact** applies the transport itself to
each pixel: the colour is encoded with $\mathrm{cct}$, moved through every iteration as in section
12.3, with the maps of the stored tail, and decoded, which avoids the table's interpolation error
and its extension; with a stored analysis that has no transport, made by another task or imported
(section 11), Exact applies the table. Both honour the mask, Apply Grade to Masked Region and the
output alpha of
section 4.3, and Transform set to CDL renders the CDL fitted to the baked table, as in the other
Tasks. Exact costs about a third of the analysis' work per sample on each rendered pixel, an
estimated 0.5 to 0.9 s per 2K frame on one core; it runs over the render window, in parallel over
rows.

### 12.7 The regraining

Code: [`regrainSolve, regrain`](pitie.h#L812-L951), [`regrainFrame`](MatchGradePitie.cpp#L283-L323).

The transfer stretches the colour distribution, which can amplify grain and compression noise.
Regrain, off by default, runs `regrain.m`'s post-process ([Pitié et al. 2007](#ref-pitie2007),
section 6), which keeps the colours of the graded frame $I_R$ and the gradients of the original
Source frame $I_0$. Smoothness weighs the smoothness constraint, so a Smoothness of 0 means no
regraining constraint: the plug-in then bypasses the whole regraining stage, the sRGB encode, the
clip to $[0, 1]$ and the decode included, and outputs the graded frame unchanged, out-of-range
values included. That is a choice of the plug-in, which departs from `regrain.m` only where that
code's weighting degenerates (at $\varsigma = 0$, its $\phi$ below vanishes only where
$\lVert\nabla I_0\rVert \gt 0$). Otherwise the regraining works on the frames encoded to sRGB and
clipped to $[0, 1]$, the range its constants assume, and computes, coarse to fine, an image $J$
that lowers

```math
\sum_{\text{pixels}} \psi\,\lVert J - I_R \rVert^2 + \phi\,\lVert \nabla J - \nabla I_0 \rVert^2,
\qquad
\psi = \min\Bigl(\tfrac{256}{5}\lVert\nabla I_0\rVert,\ 1\Bigr),
\qquad
\phi = \frac{30\cdot 2^{-l}}{1 + 10\,\lVert\nabla I_0\rVert / \max(\varsigma, 2^{-52})},
```

with $\varsigma$ the Smoothness (1 by default), $l$ the pyramid level (0 at full size), and
$\lVert\nabla I_0\rVert$ the norm over the three channels of the central differences
$I_0(x+1) - I_0(x-1)$ along each axis, the edge pixels repeated. Where the Source is exactly flat,
$\lVert\nabla I_0\rVert = 0$, so $\psi = 0$ and nothing pulls $J$ towards $I_R$: at every Smoothness
above 0, an exactly flat area, such as a letterbox bar, a clipped highlight, a computer graphics
fill or a constant matte, takes its colour from its border, by diffusion through the pyramid, rather
than its own graded colour. The pyramid halves the frame,
$\lceil w/2 \rceil \times \lceil h/2 \rceil$, while both halves stay above 20 pixels, for at most
six levels; frames are resized with MATLAB's documented bilinear `imresize` (a triangle kernel,
widened to $2/\zeta$ and scaled by $\zeta$ when shrinking by a factor $\zeta$, weights normalised,
indices mirrored at the borders, vertically first). $J$ starts as $I_0$ and is resized down with it;
at each level, coarsest first, it takes relaxed Jacobi iterations, 4 at full size, 16 at the next
level and 32, 64, 64 and 64 at the coarser ones, and is then resized up to the next finer level. One
iteration sets, at each pixel $c$, with $q$ its four neighbours (right, down, left, up, the edge
repeated) and $\bar\phi_q = (\phi_q + \phi_c)/2$,

```math
J'_c = \frac{4}{5}\cdot\frac{\psi_c\,I_{R,c} + \sum_q \bar\phi_q\,\bigl(J_q - I_{0,q} + I_{0,c}\bigr)}{\psi_c + \sum_q \bar\phi_q + 2^{-52}} + \frac{1}{5}\,J_c,
```

for every pixel from the previous iterate. A non-finite value is taken as 0 by these iterations,
since it would otherwise spread through them. The output is $J$ decoded from sRGB in each channel
whose graded value lies in $[0, 1]$, and the graded value elsewhere, a NaN included, which keeps the
grade without regraining. The regraining applies to the Matched frame whatever it is, the CDL render
included when Transform is CDL; with Apply Grade to Masked Region on, the pixels that the mask
leaves out are restored to the Source after it, so that they pass unchanged (section 4.3). Since $J$ couples every pixel to its neighbours, a render with Regrain on grades the
whole Source frame, its region of definition rather than the render window, regrains it, caches the
result per frame and per analysis, and returns the requested window; it never runs in the analysis
and is not part of the exports. It takes 0.12 to 0.14 s per 2K frame on one core, and about 160 MB.
The regraining pulls the local contrast back to the Source's, so it suits grades that keep the
contrast: on a grade that changes it, it adds about 11 code values of error. In `pitie.py`,
`regrain` runs the pyramid, `regrain_solve` the Jacobi iterations of one level and
`imresize_bilinear` the resize.

## 13. Known limitations

The parts below are known to give other numbers than the reference implementation, for one of
two reasons. Most work but follow a rule of the plug-in's own, because the reference's rule is not
identified, because its result depends on a race, or because the plug-in uses a method of its own;
each of these carries a `// NOT-REFERENCE-MATCH:` comment naming its section here. The others are
glitches of the reference that the plug-in fixes, whose rule is known: they carry no marker, since
their code sits next to an `#ifdef MATCHGRADE_NX_COMPAT` block that reproduces the reference's rule
([the companion document](MatchGrade-compat.md)). Section 14 says which of these differences the
parity tests cover, each with a strict expected failure paired with a twin bounded by the plug-in's
own distance, and why the others have no parity case.

- **Fixed reference glitches** ([the companion document, section
  2](MatchGrade-compat.md#2-what-the-compatibility-build-changes)). Eighteen behaviours in seventeen
  sections (2.3 has two), each fixed in the default build and reproduced by the compatibility build,
  whose parity cases, where they have one, are listed in section 14: the fresh CDL defaults (its 2.1); the output before
  any analysis (2.2); the log extension below and above the domain (2.3); the output alpha (2.4);
  the frames that Auto Detect reads (2.5); non-finite samples (2.6); the border of a small region of definition (2.7);
  an empty Match Different Clip selection (2.8); the LAB inverse (2.9); the grid step of the 1D
  transfer (2.10); the float32 histograms of the 1D transfer (2.11); the CDL fit's comparison with
  the threshold (2.12), its white gate (2.13), its other identity returns (2.14) and its stop with
  one free term (2.15); the CDL render's clamp (2.16); and the panel of a node made by a script
  (2.17), which in the reference keeps every parameter enabled and visible. Those with a measured
  size on real data are also among the bullets below.

- **The CDL fit** (section 8). The plug-in's fit converges; the reference's, when it runs, stops
  early, by a rule identified only for one free term (a line search of [Moré and Thuente
  1994](#ref-more1994) on a central-difference gradient, $h = 0.05$, which the compatibility build
  reproduces), so the fitted terms differ. For an exact gamma 2.2, the plug-in finds power 2.2,
  while the reference stops at about slope 1.13 and power 1.6 to 1.8, its offset $-0.14$ to
  $-0.17$, depending on the table and on rounding, whenever it does not return the identity instead (a glitch that the
  companion document describes). On 12 analyses of graded pairs, the plug-in's `cdlError` is the
  lower on all 8 that trust more than one node, and equal, 0, on the other 4. The reference
  also returns the identity in one more class of cases, whose cause is not identified.
- **The CDL fit in LAB** (section 8). The reference's fit diverges there (saturations up to
  $1.3\times 10^8$); the plug-in's stays bounded. The reference's fit does not diverge on every LAB
  table: on the parity tests' pair after one iteration, the two fits differ by at most 0.026
  (section 14).
- **Auto Detect** (section 7). The reference's bulk statistic is not identified; the score of
  section 7 disagrees with it on 80 of 449 test Sources (18 %), mostly near the boundary between
  the two choices, and on few-valued Sources. The reference also adds a term from the two extreme
  pixels, whose window and gate are identified as float32 rounding rules; the plug-in does not
  reproduce it.
- **Match Different Clip's bases beyond $E_{60}$** (section 6.4). The generator of the reference's
  angles is not identified, so the plug-in's own draws differ from the 61st iteration on. The 60
  shipped bases are known to about 0.02°.
- **Match Different Clip in YUV and LAB** (section 6.2). On the designed test pairs at $n = 9$
  and 17, where the grid-step switch cannot fire, the default build is within $6\times 10^{-4}$ of
  the reference's tables in YUV through 20 iterations, and in LAB within the inverse's difference:
  the standard inverse differs from the reference's by up to 0.05 on dark nodes (a fixed glitch,
  reproduced by the compatibility build). On the pair with saturating data in LAB, the default
  build departs by 2.7 after 8 iterations and 10 after 20, mostly through the reference's float32
  histograms (a fixed glitch, the companion document's section 2.11), and partly through an
  operation of the reference's LAB path that is not identified.
- **Match Different Clip on real footage** (sections 6.3 to 6.5). Measured on one real pair
  only, a Tears of Steel frame against a graded frame of another shot, so the numbers below describe
  that pair and are not an accuracy figure. Each difference is $|a - b|/\max(1, |b|)$, with $b$ the
  reference's node value, in the table's units (code with the log pre-LUT). With the log pre-LUT
  at $n = 17$, the default build follows the reference's tables within $5.3\times 10^{-5}$ after 2
  iterations, then departs: by 0.141 after 3 iterations, and after 6 by 0.143, 17.1 and 16.15 in
  RGB, YUV and LAB. With the linear pre-LUT at $n = 17$ after 6 iterations, it departs by 0.66, 7.9
  and 410; after 12 iterations with the log pre-LUT, by 1.65; and at $n = 32$ after 6 iterations,
  by 4.6, 69.5 and 404 in RGB, YUV and LAB with the log pre-LUT, and 41.6 in RGB with the linear
  one. Most of these maxima sit on nodes that hold no sample, which the 1D maps move by their
  extension outside the joint range (section 6.3);
  on the trusted nodes, which hold the plate's colours, the distances stay at or below 0.49
  (section 14). With the log pre-LUT at $n = 17$ through about 6 iterations, and in RGB with the
  linear pre-LUT, the main cause is the reference's float32 histograms, which drop the sparse tail
  of these clips' distributions (a fixed glitch, the companion document's section 2.11). Elsewhere,
  the main causes are the bases, known to about 0.02°, and the grid-step switches after the first
  iteration and with the log pre-LUT, which compound from one iteration to the next.
- **Match Different Clip with the log pre-LUT on clamped or sparse code tails** (sections 6.3 and
  6.5). On recorded clips whose codes are clamped or sparse at the bottom (not the Tears of Steel
  pair above, whose log-mode tails stay within $5.3\times 10^{-5}$ after 2 iterations), both builds
  leave differences at the lowest nodes from the first iteration on, up to $4.0\times 10^{-4}$ in RGB
  and $1.6\times 10^{-3}$ in YUV (relative, in code), through an operation of the reference that is
  not identified.
- **Match Different Clip's first iteration** (section 6.3): exact in RGB with the linear pre-LUT,
  except where the reference's float32 grid-step switch fires (a fixed glitch, reproduced by the
  compatibility build); with the log pre-LUT, the bullet above also applies, and the reference's
  grid-step switch follows a rule that is not identified, which neither build reproduces: on the
  real pair at $n = 32$, the first iteration with the log pre-LUT is 0.333 away in both builds
  (0.065 on the trusted nodes), the case that section 14 bounds.
- **The CDL render's clamp** (section 4.5). The reference leaves a channel's negative values
  unclamped when that channel's power is exactly 1, even if another channel's is not; the plug-in
  follows OpenColorIO and clamps them. The two agree whenever no power, or every power, is exactly
  1. On the five measured CDLs, the plug-in's rule misses the reference's renders by 0.46 to 0.50
  in the two whose powers mix exact 1s with other values, on the probes whose $s x + o$ is negative
  in such a channel, and agrees within $6.2\times 10^{-7}$ elsewhere (a glitch fixed by following
  OpenColorIO, reproduced by the compatibility build).
- **The accumulation** (section 5.3). The reference's node weights are smaller than the sample
  counts and vary from run to run with several render threads, and are exact with one thread,
  which is consistent with samples lost in a race. The plug-in's exact sums trust 4 % to 28 % more
  nodes, and up to 3.4 % of the pixels of a graded test image then differ by more than $10^{-2}$.
- **The alignment** (section 10). The reference fits the same model to feature matches and crops
  to the bounding box of its matched points; the plug-in's own estimator gives other values, mostly
  closer to the truth.
- **Rules that were not measured on the reference** (sections 6.1 and 6.3). In Match Different
  Clip, the Target's domain over its masked-out pixels, the constant channels, the identity map of
  a single-valued joint range, and the threshold's $N$ taken from the Source's frame (the runs that
  measured the stored threshold had clips of equal sizes). These are the plug-in's choices. They carry the marker, and have no
  parity test until the reference's behaviour is measured.

## 14. The tests

The plug-in's tests are of three kinds, and all of them run without the reference host except the
second. The functional tests render the plug-in on hostDemo, openfx's command-line host, or run its
core directly, and check the rules of this document on designed inputs. The parity tests, in the
repository's reference-host test directory `tests/nuke`, render the reference node on the reference
host, locally, and the plug-in on hostDemo, with the same inputs, and compare the pixels with a
tolerance that allows for rounding. The third kind checks the implementation of Match Different
Clip (Pitié) against `pitie.py`, its Python implementation. This section describes each in turn,
then lists what the parity tests do not cover and why.

### 14.1 The functional tests

The rendertests, `.github/tools/rendertest.d/MatchGrade.sh`, render the plug-in on small synthetic
images that the test script writes, and check the mean of the output or a parameter's value after
the run. They cover the output before any analysis and the two pass-through outputs (section 4.4),
Match Graded Source with the 3D LUT, on float, 8-bit and 16-bit images, and with the log pre-LUT, the
CDL fit with free and with locked powers (section 8), the Alpha mask (section 4.3), Auto-analyze Per
Frame (section 9), Match Different Clip and its Pitié task, an empty selection (section 6.6), a
`.csp` written and imported into a fresh node (section 11), and Align Target to Source (section 10).

Three ctests, built with the repository's tests, check what a mean cannot:

- `functional_matchgrade_core` rebuilds each basis $E_1$ to $E_{60}$ from the angles and row orders
  of `MatchGradeBases.h`, as section 6.4 states them, and compares it with the plug-in's; checks
  that $E_1$ is the identity and that every basis up to $E_{70}$ is orthonormal; and checks the
  `.csp` round trips of section 11: exact for a linear grade, CRLF line ends included, within
  float32 rounding for a log grade, the constraints of the metadata block on a hostile title, a
  damaged CRC, a file of another tool and three refusals; and that Auto Detect pools the reference
  frames (section 7: a linear frame followed by two frames uniform in code chooses the log
  pre-LUT). When the build finds OpenColorIO, it also
  reads the exports with OpenColorIO's readers and checks that the linear `.csp` and `.cube` match
  the plug-in's application within $10^{-6}$ inside the domain, that the log `.csp` of an identity
  table over $[0, 4]$ reads within the figures of section 11 at $n = 8$, 17 and 32, and that the
  CDL files match its CDL render within $2.5\times 10^{-7}$ under a version-1 configuration and
  within $7.5\times 10^{-6}$ under version 2 where $s x + o \ge 0$.
- `functional_matchgrade_hostdemo` checks on hostDemo that a Smoothness of 0 outputs the graded
  frame bit for bit, an exactly flat area and values above 1 included (section 12.7), and that the
  panel states of a node made by a script follow section 1.1 from the start. hostDemo reports each
  parameter's enabled and secret states at chosen points of its `-s` sequence (`-s @dump-params`),
  and sends the begin-edit and end-edit actions where asked (`-s @begin-edit`, `-s @end-edit`); in
  the compatibility build, the same test checks that the states are left as they are before the
  first begin-edit action, are set by it, and keep following every change after the end-edit
  action ([the companion document, section 2.17](MatchGrade-compat.md#217-the-panel-of-a-node-made-by-a-script)).
- `functional_matchgrade_pitie_cxx17` and `_cxx20` are the Pitié checks of section 14.3.

### 14.2 The parity tests

Each parity case runs the same steps on both sides, in the same order: the knob values, then the
buttons that add the reference frames and analyse, which the reference host presses from its Python
interface and hostDemo with its `-s` option. The reference node runs on one render thread, since
with several its node weights vary from run to run (section 13, the accumulation). The images are
synthetic, written by the test script: pseudo-random colours of 23 to 31 levels per channel, a
gain, a power or a gamma of them for the graded Target, other colours for the different clip, and
for some cases a Source with probe colours that the analysis does not see (their alpha is 0, and
the case analyses through the Alpha mask but grades every pixel), so that the fill and the
extension are compared too. They have the size of the project, 720 × 576, so that the nodes hold
enough samples to be trusted at the cases' resolutions (section 5.4), and one pixel in 8 × 8 is
compared, 6,480 pixels.

The standard tolerance is $10^{-4}$ on each pixel. A known difference is a strict expected failure
at that tolerance, paired with a passing twin that bounds it, so that the accepted deviation passes
and a regression fails. The twin either counts the pixels allowed past the standard tolerance and
bounds them by an outlier tolerance, or, where every compared pixel differs, raises the tolerance
for all of them, when that bound is tight, well below the signal range. Each bound is set just
above the largest deviation that the plug-in shows. A difference of the first kind of section 13,
a rule of the plug-in's own, is filed under the plug-in's tracking issue; a fixed glitch of the
reference is a documented difference, and the compatibility build passes it at the standard
tolerance.

| Case | What it compares | Default build | Compatibility build |
|---|---|---|---|
| before analysis | section 4.4 | expected failure, every pixel (companion 2.2) | pass |
| output Source, output Target | section 1 | pass | pass |
| graded gain: defaults, 3D LUT; graded power: 3D LUT, log pre-LUT, LUT Resolution 17 | sections 4.1, 4.2, 5, 7 | pass | pass |
| graded gain, output alpha | section 4.3 | expected failure, every pixel (companion 2.4) | pass |
| graded gain, probes, linear and log | the fill and the extension, sections 4.1, 4.2, 5.5 | pass | pass |
| graded gain, Alpha mask; Inverted Alpha mask, binary and soft | section 4.3 | pass | pass |
| graded gain, per frame | section 9 | pass | pass |
| graded gain, CDL; graded power, CDL; graded gamma 2.2, CDL | section 8, the CDL fit of section 13 | expected failure; twins: every pixel within 0.003, 0.0042 and 0.019 | the same |
| graded gamma 2.2, CDL power only | the one-term fit | pass | expected failure; twin: 5,609 pixels within $1.6\times 10^{-4}$ (companion 2.15) |
| CDL render: locked, powers 1, no power 1 | section 4.5 | pass | pass |
| CDL render, mixed powers | section 4.5, the CDL render's clamp of section 13 | expected failure; twin: 1,258 pixels within 0.15 (companion 2.16) | pass |
| different clip: 1 and 2 iterations, log pre-LUT, YUV | sections 6.1 to 6.5 | pass | pass |
| different clip, defaults (6 iterations) | section 6, the bases and Match Different Clip in section 13 | expected failure; twin: 1,778 pixels within 0.025 | the same |
| different clip, LAB | section 6.2 | expected failure; twin: 179 pixels within 0.004 (companion 2.9) | pass |
| different clip, empty selection | section 6.6 | expected failure, every pixel (companion 2.8) | pass |
| different clip, CDL; different clip, LAB CDL | section 8 after Match Different Clip, the CDL fit of section 13 | expected failure; twins: every pixel within 0.02 and 0.027 | the same |

The table names each case as the test file does, without its plug-in prefix; "companion" refers to
the sections of [the companion document](MatchGrade-compat.md). The LAB CDL case is one iteration
on a pair where the reference's fit stays bounded: the reference diverges in LAB only on other
tables (section 13), so this case is bounded by a value twin like the other CDL cases.

Three more parity tests compare the parameters rather than the pixels. The parameter-order test
checks that the plug-in's parameters follow the reference's knob order (section 1.1). The
parameter-range test checks the display ranges against the reference's sliders and the hard ranges
against what the reference renders beyond them: the hard limits of LUT Resolution and Iterations
are a documented difference (the appendix), and in the default build the renders of the offset and
the power at their defaults are another, since the reference's fresh node has other defaults (the
companion document's section 2.1), which the compatibility build reproduces. The panel test
compares the enabled and visible states of MatchGrade's parameters, the export controls aside, on a
fresh node and on one set to Match Different Clip. Against the reference's node made by a script,
headless, where every compared parameter is enabled and visible, the default build is a documented
expected failure, since it sets the states from the start (section 1.1); its twin compares only
the parameters that the reference's opened panel also has enabled and visible, and passes. Against
the states that the reference's node has once its panel has been opened, recorded in an interface
session for the same parameter values, the default build passes. In the compatibility build the
roles swap: the second comparison is the strict expected failure, since that build waits for a
begin-edit action, and its twin, the same comparison after a begin-edit action, passes, as it does
in the default build. The first comparison is a strict expected failure there too, because
`cdlError` stays disabled as a read-only display where the reference's script-made node has it
enabled; its twin leaves `cdlError` out and passes. The plug-in's side runs on hostDemo, since the reference host's
non-commercial mode, which runs the tests, does not load third-party plug-ins.

### 14.3 Match Different Clip (Pitié)

`MatchGrade/tests/test_pitie.cpp`, built against `pitie.h` as C++17 and as C++20 with every
optimisation on, runs the transfer on the synthetic cases that `MatchGrade/tests/cpp_check.py`
writes, and the script compares the moved samples, the baked tables and the regrained frames with
those of `pitie.py`: synthetic clouds with each rotation choice, weights, a relaxation below 1,
fewer bins and the log pre-LUT, a constant channel baked with the log pre-LUT, display images,
scene-linear plates in both working spaces, and the subset of section 12.1 with both seeds, which
must agree index for index. The random rotations are compared one for one. The optimised table of
`pitie.h` is compared by its potentials $\Phi$ (section 12.3), within $10^{-6}$ relative, and by the
orthonormality of its bases: its optimum is degenerate, since bases that differ by the signs or the
order of their axes, and other symmetric choices, have the same potential, so `pitie.py`'s
regeneration of the table can land on another of them on another platform. The checks then run the
model with the shipped table. A Smoothness of 0 is checked for the same bypass as in section 14.1,
at both implementations' level.

The tolerance is $10^{-6}$ of the range on scene-linear data and $10^{-10}$ on display data, which
allows for fused multiply-adds moving a sample across a bin edge. It holds on plate-like data: the
test's synthetic plate has areas of highlights, two highlight colours and texture, as real plates
do. Two conditions break it, and the test avoids both. A lone sample in a far bin of a heavy-tailed
cloud, such as a log-normal one in the linear working space, moves by up to about $10^{-5}$ of the
range when a fused multiply-add moves it across a bin edge, 3 samples of 30,000 in the case that
was measured. And a table node that coincides with the brightest pixel in all three channels sits
on the edge of every projection's range, where the map is ill-conditioned: a relative change of
$10^{-13}$ in the input moved such a node by 10 %. The same test runs both implementations with the
published bin offset of section 12.2, the only place where that offset exists, and compares them
with each other; `pitie.py`'s published-offset mode was itself checked once against the published
MATLAB code under GNU Octave (within $3\times 10^{-13}$), a check that is not part of the plug-in's
tests.

### 14.4 What the parity tests do not cover

Some of the behaviours that this document and its companion state about the reference have no
parity case, for one of three reasons.

The first is data that the repository does not hold. The parity tests use only images that their
script writes, so the measurements on real footage and on the study's recorded clips stay outside
them: Match Different Clip on the real pair and with the log pre-LUT on clamped or sparse code
tails, Match Different Clip in YUV and LAB through 20 iterations and on saturating data, the LAB
divergence of the reference's CDL fit, Auto Detect's disagreements on the 449 recorded Sources, and
the alignment against its known truth. Their figures in section 13 come from unpublished black-box renders of the reference
([Sources of the measurements](#sources-of-the-measurements)). The cases above cover the
same stages on synthetic pairs: Match Different Clip matches the reference at 1 and 2 iterations
and has its twin at 6, and Auto Detect agrees with the reference on the cases' Sources.

The second is what the harness cannot set up or read. Every rendered pixel of a case lies inside
the analysed domain, since the domain spans the Source's masked-out pixels too and each clip is one
image, so the log extension of the companion document's section 2.3 is not reached. A NaN output,
which the non-finite samples of its section 2.6 and a single empty selection of its section 2.8
give, is read by hostDemo as an unwritten pixel, so those renders cannot be compared; both were
checked on black-box renders instead (the case of two empty selections, which renders no NaN, has
its parity case). The border of a small region of definition (its section
2.7) needs Read nodes with data windows smaller than the format, where the harness gives each image
its own format, and the reference then refuses the analysis. The reference's race (section 13, the
accumulation) is avoided, not measured, by its single render thread. Auto Detect's frames (its
section 2.5) need a Source that changes from one reference frame to the next, where the harness
gives each clip one image at every frame; the functional test `functional_matchgrade_core` checks
such a Source instead, in the build it is configured with (the compatibility build's rule when
`MATCHGRADE_NX_COMPAT` is defined).

The third is rules that were never measured on the reference, or that fire only in conditions that
the cases do not meet: the plug-in's own rules of section 13's last item and the bases beyond
$E_{60}$; the grid-step switch of the companion document's section 2.10, for which the first
iteration's cases pass at the standard tolerance in both builds; the float32 histograms of its
section 2.11, which separate from double precision only on large clips; and the CDL fit's
comparison at the threshold, its white gate and its other identity returns (its sections 2.12 to
2.14), which need a weight exactly at the threshold, a trusted node at the position 1, which the
cases' domains do not reach, or exact patterns in the table.
Black-box renders of the reference, which are not published, are their evidence.

## Appendix: the parameters

The parameters are listed in the plug-in's order, which is the reference's knob order with the
plug-in's own parameters inserted; the parity tests check that order and the script names. Where
the reference has the parameter, the script name is the reference's knob name; the others are the
plug-in's.

| Parameter | Script name | Kind | Default | Values | Function |
|---|---|---|---|---|---|
| Task | `matchGradeTask` | choice | Match Graded Source | Match Graded Source, Match Different Clip, Match Different Clip (Pitié) | paired frames, or a different clip (sections 5, 6, 12) |
| Analysis | `analysisType` | choice | Analyze Reference Frames | Analyze Reference Frames, Auto-analyze Per Frame | one grade from reference frames, or one per frame (Match Graded Source) |
| Mask | `mask` | choice | None | None, Alpha, Inverted Alpha | the alpha selects the analysed and the graded pixels (section 4.3) |
| Apply Grade to Masked Region | `applyToMask` | Boolean | on | | grade only the selected pixels |
| Output | `output` | choice | Matched | Matched, Source, Target | what the plug-in outputs |
| Align Target to Source | `alignTargetToSource` | button | | | estimates Scale and Translation (section 10) |
| Scale | `alignScale` | 2D | 1, 1 | | the alignment's scale per axis |
| Translation | `alignTranslation` | 2D | 0, 0 | | the alignment's translation, in canonical coordinates (section 10) |
| Crop Target | `autoCrop` | Boolean | off | | restricts the analysis to the overlap |
| Show Aligned Target | `showAlignedTarget` | Boolean | off | | outputs the aligned Target |
| Source reference frames | `sourceRefFrames` | frame list | none | | the Source frames that the analysis reads |
| Add Current Frame, Remove Current Frame (Source) | `addSourceRefFrame`, `deleteSourceRefFrame` | buttons | | | add or remove the frame the host shows |
| Target reference frames | `targetRefFrames` | frame list | none | | the Target frames (the two Match Different Clip tasks) |
| Add Current Frame, Remove Current Frame (Target) | `addTargetRefFrame`, `deleteTargetRefFrame` | buttons | | | likewise for the Target |
| Transform | `transform` | choice | 3D LUT | 3D LUT, CDL | the form of the grade that is applied |
| Pre LUT | `prelut` | choice | Auto Detect | Auto Detect, Linear, Logarithmic | the 1D shaper of the table (sections 4.2, 7) |
| Pre LUT Used | `prelutUsed` | choice, read-only | Linear | Linear, Logarithmic | the pre-LUT of the last analysis, Auto Detect's choice included (section 1.1) |
| LUT Resolution | `lutres` | integer | 32 | slider 8 to 64, hard limits 2 to 128 | $n$, nodes per axis |
| Colourspace | `colorspace` | choice | RGB | RGB, YUV, LAB | working space of Match Different Clip |
| Iterations | `iterations` | integer | 6 | slider 0 to 20, hard limits 0 to 100 | Match Different Clip's passes |
| Iterations (Pitié) | `pitieIterations` | integer | 10 | slider 0 to 30, hard limits 0 to 50 | Match Different Clip (Pitié)'s iterations (section 12.3); 0 is the identity |
| Rotations | `pitieRotations` | choice | Optimised | Optimised, Random | the shipped table of 50 bases, or six axes per iteration: the RGB axes and a fixed second basis, all six rotated together at random from the second iteration on (section 12.3) |
| Seed | `pitieSeed` | integer | 0 | hard limits 0 to 2147483647 | the random rotations' generator state (Random only) |
| Relaxation | `pitieRelaxation` | real | 1 | slider and hard limits 0 to 1 | the step $\rho$ of each iteration (section 12.3) |
| Bins | `pitieBins` | integer | 300 | slider 64 to 1024, hard limits 16 to 4096 | the bins of each 1D transfer (section 12.2) |
| Working Space | `pitieWorkingSpace` | choice | ACEScct | ACEScct, Linear | the encoding that the transfer runs on (section 12.4) |
| Apply | `pitieApply` | choice | 3D LUT | 3D LUT, Exact | bake the transport into the table, or apply it per pixel (section 12.6) |
| Regrain | `pitieRegrain` | Boolean | off | | the regraining post-process (section 12.7) |
| Smoothness | `pitieSmoothness` | real | 1 | slider 0 to 5, hard limits 0 to 100 | the weight of the regraining's smoothness constraint; 0 bypasses the regraining stage, its sRGB encode, clip and decode included, and outputs the graded frame unchanged, and at any other value exactly flat Source areas take their border's colour (section 12.7) |
| Analyze Reference Frames | `analyzeRefFrames` | button | | | computes the grade |
| Slope | `slope` | RGB | 1 | slider 0 to 1, no hard limit | the fitted CDL slope, editable |
| Lock (Slope) | `lockSlope` | Boolean | off | | keep the slope when the CDL is refitted |
| Offset | `offset` | RGB | 0 | slider 0 to 1, no hard limit | the fitted CDL offset, editable |
| Lock (Offset) | `lockOffset` | Boolean | off | | keep the offset |
| Power | `power` | RGB | 1 | slider 0 to 1, no hard limit | the fitted CDL power, editable |
| Lock (Power) | `lockPower` | Boolean | off | | keep the power |
| Saturation | `saturation` | scalar | 1 | slider 0 to 1, no hard limit | the fitted CDL saturation, editable |
| Lock (Saturation) | `lockSaturation` | Boolean | off | | keep the saturation |
| `cdlError` | `cdlError` | RGB, read-only | 0 | | the CDL fit's error per channel |
| Recalculate CDL | `calculateCDL` | button | | | refits the unlocked terms to the table |
| Export File | `outfile` | file path | | `.csp`, `.cube` (3D LUT); `.cc`, `.ccc`, `.cdl` (CDL) | the export file; its extension chooses the format (section 11) |
| Write | `writelut` | button | | | writes the export file |
| Import File, Import | `importFile`, `importLut` | file path, button | | `.csp` | reads a `.csp` back (section 11) |

The hard limit of 128 on LUT Resolution keeps the stored block at 33.6 MB (section 3), and the
limit of 100 on Iterations bounds the analysis time, well above the panel's 20. The reference's knobs
declare 8 to 64 and 0 to 20 as forced ranges, yet a value set from a script is stored as it is, and
the reference analyses values beyond both ranges: LUT Resolution 2 to 128 gives tables of that many
points, and 21 or 100 iterations render differently from 20. The plug-in's limits of 2 to 128 and 0
to 100 cover these values and bound them, and the parity tests list the difference from the forced
ranges as documented. The sliders of the CDL terms span 0 to 1, as
the reference's do, and the terms have no hard limit, since a fitted or typed value beyond the
slider renders.

## Appendix: the alignment, step by step

This appendix specifies the estimate of section 10 in full. $A$ is the Source and $B$ the Target,
with the data-window origins $o_A$ and $o_B$ in pixels. Inside the estimate, coordinates are array
indices $u = p - o - \tfrac12$, in which the model reads $`u_A = s\,u_B + t'`$ with
$`t' = s\,(o_B + \tfrac12) + t - o_A - \tfrac12`$; the result is converted back to $(s, t)$ at the
end. Products of vectors are per axis.

1. **Luma and the analysis level.** Each image becomes its Rec. 709 luma
   $0.2126R + 0.7152G + 0.0722B$; alpha is ignored. Both are box-averaged by the same integer
   $d = \lceil \max(\text{widths}, \text{heights}) / 1024 \rceil$ (1 up to 1024 pixels, 2 for HD
   and 2K, 4 for UHD and 4K). At level $d$, index $v$ stands for the full-resolution index
   $`u = d\,v + (d - 1)/2`$.
2. **Content box.** Rows and columns are trimmed from the outside while their range (maximum minus
   minimum) is at most $10^{-3}$ of the image's 1st-to-99th-percentile range, which removes
   letterbox bars, borders and data-window padding whatever their value. A constant image has no
   box, and the estimate stops with "no detail in the Source" (or the Target).
3. **Rank transform.** Inside its content box, each luma is replaced by its rank divided by the
   pixel count minus 1, ties taking their mean rank so that flat areas stay flat; it is 0 outside
   the box. An increasing grade of the luma leaves it unchanged.
4. **Scale: Fourier–Mellin on a log-log map.**
   - The FFT size $N_y \times N_x$ is the smallest $2^a 3^b 5^c$ at least the larger height and the
     larger width of the two images at level $d$; both images use this grid, zero-padded.
   - The window-weighted mean is removed inside the content box, then a separable Hann window
     spanning the box is applied (0 outside).
   - The magnitude $\lvert\mathrm{rfft2}\rvert$ is multiplied by the high-pass emphasis
     $W_{\mathrm{hp}} = (1 - X)(2 - X)$, $X = \cos(\pi f_x)\cos(\pi f_y)$, $f$ in cycles per pixel
     ([Reddy and Chatterji 1996](#ref-reddy1996)).
   - The log-log map has $128 \times 128$ samples at $f_x = e^{a_i}$ and $f_y = \pm e^{a_j}$, $a$
     evenly spaced from $\ln(4 / \min(N_x, N_y))$ to $\ln 0.40$, by bilinear interpolation of the
     magnitude, with the values $\ln(m + 10^{-3}\max m)$. Each image has two maps, one for
     $f_y \gt  0$ and one for $f_y \lt  0$; the other two quadrants mirror them.
   - Each map has its mean removed and a 2D Hann window, is zero-padded to $256 \times 256$ and
     transformed; the cross-power spectra of the two quadrants are summed, divided by
     $`\lvert X \rvert + 10^{-3}\,\overline{\lvert X \rvert}`$, and inverted. A scale $s$ moves the
     magnitude as $\lvert\hat B\rvert(f) \propto \lvert\hat A\rvert(f/s)$, a shift of
     $(\ln s_x, \ln s_y)$ on the map, so a peak at map offset $k$ gives $`\ln s = -k\,\Delta a`$, with
     $\Delta a$ the map step. The search is limited to $\lvert\ln s\rvert \le \ln 2$, and the three
     highest peaks (non-maximum suppression radius 3) are kept, each with a three-point parabolic
     sub-bin offset per axis.
   - A log-polar map of the same magnitudes (128 log radii over the same range, 180 angles over
     $[0, \pi)$, correlated the same way, the angle axis circular) gives an isotropic scale
     candidate and a first rotation estimate.
   - The scale candidates are the three log-log peaks, the log-polar scale and the identity,
     without duplicates (within $2\times 10^{-3}$ in $\ln s$).
5. **Translation by phase correlation.** For each scale candidate, the Target is resampled with
   the scale undone, $\tilde B(v) = B(v/s)$, with the filter of step 11; its box is the scaled content box
   inset by 2 pixels, and $A$ and $\tilde B$ are windowed, mean removed first, by a Tukey window of taper
   fraction 0.25 on their boxes. The phase correlation
   $`r = \mathrm{irfft2}\bigl(\hat A\,\overline{\hat{\tilde B}} / (\lvert\hat A\,\overline{\hat{\tilde B}}\rvert + 10^{-3}\,\overline{\lvert\cdot\rvert})\bigr)`$
   on the $N_y \times N_x$ grid peaks at $t'$. The three highest peaks (suppression radius 4) are
   kept with parabolic sub-pixel offsets, and the scale candidate whose highest peak is highest
   wins.
6. **Position candidates.** Each kept peak, with both circular representatives per axis ($k$ and
   $k \mp N$), is scored by the zero-mean normalised cross-correlation (ZNCC) of the two rank
   images over their overlap (blurred with $\sigma = 1$, one sample every $\min(h, w)/128$ pixels,
   with at least 10 % of the Target box overlapping). The best is kept; among candidates within
   0.01 of the best ZNCC, the one that moves the Target box's centre least.
7. **Refinement.** A robust Gauss–Newton fit of $`B(u) \approx Q(A(s\,u + t'))`$, with $Q$ a cubic
   polynomial (four coefficients, starting at the identity) that absorbs a smooth difference
   between the two rank images. The unknowns are $s_x, s_y, t'_x, t'_y$ and the four coefficients.
   - The samples are a regular grid of at most 65,536 Target pixels of the content box inset by 2
     pixels, those whose image lies in the Source's box inset by 2 pixels.
   - Both rank images are blurred by a Gaussian of $\sigma = 2$, then 1, then 0.5 analysis pixels
     (radius $3\sigma$), with at most 8 iterations per $\sigma$, stopping when
     $`\lvert\Delta t'\rvert + 128\,\lvert\Delta s\rvert \lt  10^{-4}`$.
   - The weights are Huber's, with $`k = 1.345 \times 1.4826\,\mathrm{MAD}`$ of the residuals, so
     that outliers such as a foreign object, a hole or a burnt-in title lose their weight.
   - Values and gradients of $A$ at non-integer positions use the filter of step 11; the gradients
     are central differences of the blurred image.
   - When $d \gt  1$, the result is taken to full resolution,
     $`t'_{\mathrm{full}} = d\,t' + c - s\,c`$ with $c = (d - 1)/2$, and refined for 3 more iterations
     at $\sigma = 1$ on the full-resolution rank images.
8. **Ambiguity.** The two best other candidates of step 6, more than 2 pixels away and with a ZNCC
   at least half the best, are refined too ($\sigma = 2$, then 1). The match is ambiguous, a
   repeated pattern or two layers moving differently, if one of them converges more than 1 pixel
   away from the result at the Target box's centre, on at least 70 % of the result's overlap, and
   $`1 - z_{\mathrm{alt}} \le 1.5\,(1 - z) + 0.01`$, with $z$ the ZNCC.
9. **Rotation check.** An affine refinement (4 iterations, $\sigma = 1$) from the result; its
   rotation is $\tfrac12(m_{10}/m_{11} - m_{01}/m_{00})$, in degrees.
10. **Decision.** The tests of section 10's table, with these definitions: the condition number is
    that of the last Gauss–Newton step's geometric Hessian, with the photometric terms eliminated
    (Schur complement) and the scales expressed as displacements at the content box's half width
    and half height; the uncertainty is the largest standard deviation of the mapped position at
    the four corners of the content box, from the covariance $\sigma^2 H^{-1}$ of the last step's
    geometric block, with $\sigma^2$ the weighted residual variance but at least $0.01^2$ (rank
    units). The status line names every test that fails: "the aligned images do not match", "too
    little detail: the content fixes the position but not the scale", "the estimate is uncertain",
    "the correlation peak is not distinct", "the match is ambiguous", "rotation of x° detected: the
    alignment has no rotation", "the scale is out of range" and "the overlap is too small".
11. **Resampling filter.** Keys cubic convolution with $a = -0.5$
    ([Keys 1981](#ref-keys1981)), $4 \times 4$ taps, separable, in the analysis, the refinement and
    Show Aligned Target; its support is 2 pixels.
12. **Crop.** The overlap of the transformed Target content box and the Source's format, inset by
    the filter's support and rounded inwards to whole Source pixels:
    $x_0 = \lceil \max(X_0, \min(q_0, q_1)) + 2 \rceil$ and
    $x_1 = \lfloor \min(X_1, \max(q_0, q_1)) - 2 \rfloor$, with $`q = s\,p + t`$ at the box's edges and
    $[X_0, X_1]$ the Source format's horizontal extent, and the same in $y$.

## Sources of the measurements

The figures that this document gives for the reference implementation come from black-box renders
of it: synthetic pairs and real plates analysed and rendered through its public scripting
interface, with the outputs compared numerically. Those renders and their scripts are not
published. The figures that the repository checks are named with their check, and the checks
reproduce them:

- the parity cases of `tests/nuke/cases/MatchGrade.py` and `tests/nuke/test_matchgrade_panel.py`
  (section 14.2), for the behaviours that they cover, with the deviations that their twins bound;
- the ctest `functional_matchgrade_core` (section 14.1), for the bases (section 6.4) and for the
  reading of the exports through OpenColorIO (section 11);
- the rendertest "different clip", for the 1D transfer's tie allowance (section 6.3);
- `doc/figures.py`, for Figure 1 (section 5.5);
- `test_pitie.cpp` with `cpp_check.py`, for the tolerances of Match Different Clip (Pitié)
  (section 14.3).

The figures of section 13 on real footage, on the recorded clips and on the alignment's warped
plates have no check in the repository (section 14.4).

## References

- <a id="ref-acescct"></a>Academy of Motion Picture Arts and Sciences, "ACEScct — A
  Quasi-Logarithmic Encoding of ACES Data for use within Color Grading Systems", S-2016-001,
  2016, <https://docs.acescentral.com/encodings/acescct/>. [↩ §12.4](#124-the-working-space)
- <a id="ref-colourtransfer"></a>F. Pitié, [frcs/colour-transfer](https://github.com/frcs/colour-transfer),
  the authors' MATLAB code, GPL-2.0, commit
  [50397f0](https://github.com/frcs/colour-transfer/tree/50397f0): `colour_transfer_IDT.m`,
  `pdf_transfer.m`, `generate_rotations.m` and `regrain.m`; `pitie.h` and `pitie.py` port it,
  under GPL-2.0 or any later version with the author's permission. [↩ §12](#12-match-different-clip-pitié)
- <a id="ref-gortler1996"></a>S. J. Gortler, R. Grzeszczuk, R. Szeliski and M. F. Cohen, "The
  Lumigraph", Proceedings of SIGGRAPH 96, pp. 43–54, 1996, section 3.3 (pull-push hole filling).
  [doi:10.1145/237170.237200](https://doi.org/10.1145/237170.237200).
  [↩ §5.5](#55-the-fill)
- <a id="ref-keys1981"></a>R. Keys, "Cubic Convolution Interpolation for Digital Image
  Processing", IEEE Transactions on Acoustics, Speech, and Signal Processing 29(6), pp. 1153–1160,
  1981. [doi:10.1109/TASSP.1981.1163711](https://doi.org/10.1109/TASSP.1981.1163711).
  [↩ §10](#10-align-target-to-source)
- <a id="ref-lagarias1998"></a>J. C. Lagarias, J. A. Reeds, M. H. Wright and P. E. Wright,
  "Convergence Properties of the Nelder–Mead Simplex Method in Low Dimensions", SIAM Journal on
  Optimization 9(1), pp. 112–147, 1998. [doi:10.1137/S1052623496303470](https://doi.org/10.1137/S1052623496303470).
  [↩ §12.3](#123-the-iterations-and-the-rotations)
- <a id="ref-more1994"></a>J. J. Moré and D. J. Thuente, "Line Search Algorithms with Guaranteed
  Sufficient Decrease", ACM Transactions on Mathematical Software 20(3), pp. 286–307, 1994.
  [doi:10.1145/192115.192132](https://doi.org/10.1145/192115.192132).
  [↩ §13](#13-known-limitations)
- <a id="ref-ocio"></a>OpenColorIO 2.6.0 (tag `v2.6.0`, commit
  [10a43ec](https://github.com/AcademySoftwareFoundation/OpenColorIO/tree/10a43ec1df03d072ca9a9e2fb3f26e454b0900d8)):
  `src/OpenColorIO/ops/cdl/CDLOp.cpp` (`BuildCDLOp`, the CDLTransform under version-1 and
  version-2 configurations), `src/OpenColorIO/ops/exponent/ExponentOp.cpp` (`ExponentOpCPU::apply`, the
  identity test of the exponent op), `src/OpenColorIO/fileformats/FileFormatCSP.cpp` (the `.csp`
  reader), and `FileFormatCC.cpp`, `FileFormatCCC.cpp`, `FileFormatCDL.cpp` and `cdl/CDLParser.cpp`
  in the same directory (the CDL files). [↩ §4.5](#45-the-cdl-render) [↩ §11](#11-export-and-import)
- <a id="ref-pitie2005"></a>F. Pitié, A. C. Kokaram and R. Dahyot, "N-Dimensional Probability
  Density Function Transfer and its Application to Colour Transfer", Tenth IEEE International
  Conference on Computer Vision (ICCV 2005), vol. 2, pp. 1434–1439, 2005.
  [doi:10.1109/ICCV.2005.166](https://doi.org/10.1109/ICCV.2005.166).
  [↩ §6](#6-match-different-clip) [↩ §12](#12-match-different-clip-pitié)
- <a id="ref-pitie2007"></a>F. Pitié, A. C. Kokaram and R. Dahyot, "Automated Colour Grading Using
  Colour Distribution Transfer", Computer Vision and Image Understanding 107(1–2), pp. 123–137,
  2007. [doi:10.1016/j.cviu.2006.11.011](https://doi.org/10.1016/j.cviu.2006.11.011).
  [↩ §12](#12-match-different-clip-pitié)
- <a id="ref-reddy1996"></a>B. S. Reddy and B. N. Chatterji, "An FFT-Based Technique for
  Translation, Rotation, and Scale-Invariant Image Registration", IEEE Transactions on Image
  Processing 5(8), pp. 1266–1271, 1996. [doi:10.1109/83.506761](https://doi.org/10.1109/83.506761).
  [↩ §10](#10-align-target-to-source)
- <a id="ref-steele2014"></a>G. L. Steele Jr., D. Lea and C. H. Flood, "Fast Splittable
  Pseudorandom Number Generators", Proceedings of OOPSLA 2014, pp. 453–472, 2014.
  [doi:10.1145/2660193.2660195](https://doi.org/10.1145/2660193.2660195).
  [↩ §6.4](#64-the-bases) [↩ §12.1](#121-the-samples)
- <a id="ref-vigna2015"></a>S. Vigna, `splitmix64.c` (2015, public domain),
  [prng.di.unimi.it/splitmix64.c](https://prng.di.unimi.it/splitmix64.c).
  [↩ §6.4](#64-the-bases)
