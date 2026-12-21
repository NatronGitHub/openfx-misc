# MatchGrade: the compatibility build

## TL;DR

MatchGrade's parameters and tasks follow those of a commercial MatchGrade node, the reference
implementation, and its equations were fitted to that node's renders. Eighteen behaviours of those
renders look like glitches or bugs, and their rule is known, wholly or in part, so the default build
of MatchGrade fixes them, and a build with the preprocessor macro `MATCHGRADE_NX_COMPAT` reproduces
them. This document describes them, one by one: what the default build does, what the compatibility
build does instead, and why the default differs. It ends with a caveat about saved parameter
defaults and with the differences that no build reproduces.

## Summary

The behaviours fall into two kinds. Most are defects that a user would see. With the log pre-LUT,
the reference extends the table outside the analysed range in cell coordinates, which divides by the
width of the lowest cell: on a plate with a few negative pixels, that cell is about $10^{-6}$ wide,
and those pixels render as values of up to $10^5$; above the range, the same rule loses part of the
grade's slope, so that even an identity analysis is not the identity there. Pixels that the 3D LUT
grades lose their alpha; a node that has never been analysed renders transparent black; one NaN or
infinite sample turns the table, or every render, into NaN, and so does an empty selection in Match
Different Clip; Auto Detect reads the first reference frame alone; the LAB inverse is not
the inverse of the forward conversion near black; and a float32 rounding of a range moves the top
node of Match Different Clip's 1D transfer by up to one grid step, an eighth of the range at
$n = 8$. The CDL has the
reference's fresh defaults, which render as a constant; its fit returns the identity on a few
exact patterns of the data, a pure power among them, and with a single free term stops before the
minimum; and its render leaves negative values unclamped in a channel whose power is exactly 1
while another's is not. Match Different Clip's histograms and their cumulative sums are float32,
which drops the sparse tail of a large clip's distribution and moves the reference's tables away
from the default build's on a real pair: by 0.14 after three iterations at $n = 17$, and by more
later. In the reference, a node made by a script gets no panel states: every parameter stays
enabled and visible.

The others only change numbers on frames that an OpenFX host never supplies, or at the threshold
itself: a one-pixel black border around a small region of definition, and the comparison that the
CDL fit uses against the threshold. The default build
fixes all eighteen, and the compatibility build keeps each reference rule in a block of its own,
for parity tests and for users who need the reference's numbers. Because one of the blocks changes
parameter defaults, a node that was never analysed reads differently in the two builds.

## Introduction

A plug-in that follows another node has to decide, for each behaviour of that node's renders,
whether it is a feature that users rely on or an accident of its implementation. MatchGrade keeps
the features: the parameters, their defaults and ranges, the documented workflow, and the visible
result of every stage. It fixes the behaviours that a user would see as defects. Where the rule
behind such a defect is identified, it stays available in a build of its own, so that the parity
tests can check that rule, and so that a user who needs the reference's numbers can have them.

[MatchGrade: the algorithm](MatchGrade.md) describes what the default build computes. That design
was built from black-box renders of the reference implementation: the same inputs given to both,
the stored tables read back, and the rules fitted until they reproduced the renders. Every
statement below about the reference implementation is a statement about those renders: "the
reference does $X$" means that a model with that rule reproduces them, not that its code is known
to compute it that way. The tests that compare the two builds with the reference implementation
are the plug-in's parity tests, which render the reference node and the plug-in on the same inputs
and compare the pixels with a tolerance that allows for rounding. A known difference is a strict
expected failure, paired with a passing twin that bounds it.

Section 1 says how the compatibility build is made and what it is for. Section 2 describes the
behaviours that only the compatibility build reproduces, in seventeen sections grouped by the stage
they belong to: the state of a node that has never been analysed (2.1, 2.2), the application (2.3,
2.4, and the CDL render, 2.16), the samples and the domain (2.5 to 2.8), Match Different Clip
(2.9 to 2.11), the CDL fit (2.12 to 2.15) and the panel (2.17); section 2.3 holds two behaviours,
because one reference rule gives both.
Section 3 explains why the compatibility build changes what a saved project means for a node that
was never analysed. Section 4 lists the differences that no build reproduces, because they depend
on a race, on the state of a host session, or on a rule that is not identified.

## 1. The compatibility build

`MATCHGRADE_NX_COMPAT` is not defined by default, and no build option or parameter defines it: it
is set by hand on the compiler's command line; with CMake, append `-DMATCHGRADE_NX_COMPAT` to
`CMAKE_CXX_FLAGS`. The parameters, their labels and their hints are the
same in both builds and describe the default build; only the defaults of the CDL terms differ
(section 2.1). Each behaviour sits in an `#ifdef MATCHGRADE_NX_COMPAT` block next to the default
code, with a comment that names its section here and says why the default differs. A project saved
by one build opens in the other, since the stored analysis has the same format; it renders
differently wherever one of the behaviours below applies. A `.csp` is imported the same way in both
builds.

Match Different Clip (Pitié) has no counterpart in the reference, so the blocks are written for the
reference's tasks, Match Graded Source and Match Different Clip, and Auto-analyze Per Frame. A Pitié
node in a compatibility build still goes through the code that it shares with them: the blocks that
act on the node and its parameters, or on the shared table render and CDL code, apply to every task
(sections 2.1 to 2.4 and 2.12 to 2.17), while those that act on the analysis's samples apply only to
the reference's tasks (sections 2.5 to 2.8), and a Pitié analysis keeps the default build's rules
there, its identity table for an empty selection included. Sections 2.9 to 2.11 belong to Match
Different Clip's own transfer, which the Pitié task does not use.

## 2. What the compatibility build changes

### 2.1 The CDL defaults of a fresh node

Code: [MatchGrade.cpp#L347](MatchGrade.cpp#L347).

The default build gives a fresh node the CDL identity: slope 1, offset 0, power 1 and saturation 1
([MatchGrade.md, section 4.5](MatchGrade.md#45-the-cdl-render)). The compatibility build gives it
the reference's defaults, slope 1, offset 1, power 0 and saturation 1, as `defineDoubleParam`
defaults. The values do nothing until an analysis writes the fitted CDL, but they are visible in
the panel and, with Transform = CDL, they would render as a constant: the identity is what a user
expects of a CDL that nothing has set. The block changes only the parameter defaults. Section 3
explains what that means for saved projects.

### 2.2 The output before any analysis

Code: [MatchGrade.cpp#L2513](MatchGrade.cpp#L2513).

The default build passes the Source through before any analysis: the identity grade, with the
Source's alpha ([MatchGrade.md, section 4.4](MatchGrade.md#44-before-any-analysis)). The
compatibility build renders transparent black, as the reference does. The black looks like the
same defect as the lost alpha of section 2.4, an alpha that is never written. A failed analysis
already gives the identity, so with the pass-through a never-analysed node and a failed analysis
look the same.

### 2.3 The log extension outside the domain

Code: [MatchGradeCore.cpp#L263](MatchGradeCore.cpp#L263).

The default build extends a log table outside the domain with the secant in Source values, of
length $\lambda = 1/n$, whichever channels are out and on whichever side
([MatchGrade.md, section 4.2](MatchGrade.md#42-log-pre-lut)). The compatibility build applies the
secant in *cell coordinates*, as the reference does, for every colour outside the domain. Each
channel's coordinate is $u_c = i + f_c$, with the cell $i$ and the fraction $f_c$ of section 4.2 and
$f_c$ not clamped; with $u^{\mathrm c}$ the coordinate clamped to $[0, n - 1]$,
$\delta_c = (h_c - \ell_c)/(n - 1)$ the node step in code, the excess
$`e_c = (u_c - u^{\mathrm c}_c)\,\delta_c`$ (the excess in cell coordinates scaled by the node step,
not $C(x_c) - h_c$) and $\hat e = e/\lVert e \rVert$,

```math
y = T(u^{\mathrm c}) + \frac{\lVert e \rVert}{\lambda}\,\Bigl(T(u^{\mathrm c}) - T\bigl(\mathrm{clamp}(u^{\mathrm c} - \lambda\,\hat e / \delta)\bigr)\Bigr),
```

with the division by $\delta$ per channel and $T$ the interpolation of section 4.2 at a cell
coordinate. Two behaviours follow from it.

Below the domain, the rule divides by the width of the lowest cell. A Source whose minimum lies
below $-0.010915$ stores the clamped code $-1.0899$ as its minimum, so the lowest cell is of the
order of $10^{-6}$ wide in linear values. On the plate of shot 02_3a of
[Tears of Steel](#ref-tos), 1,554 pixels lie below the domain, Auto Detect chooses log, and those
pixels render between $-48{,}159$ and $78{,}015$ for a plain grade, and up to about $10^5$ with
other grades. This is the defect with the
largest effect on real plates. The reference's renders follow the compatibility rule with a median
relative difference of $6\times 10^{-4}$ to $5\times 10^{-3}$: in a cell that narrow, float rounding
of the node positions decides the last digits.

Above the domain, the step back of $\lambda$ in code spans more than one cell when the node step in
code is small, and the extension then loses part of the grade's slope, so that the identity is not
kept. With an identity analysis on the code domain $[0.2, 0.6]$ in every channel, a colour whose
green lies 0.5 above the top (the linear value 1.0744) renders 0.966 at $n = 8$ and 1.0385 at
$n = 32$ in linear values, where the default build gives 1.0744.

### 2.4 The output alpha

Code: [`gradedAlphaIsZero`](MatchGrade.cpp#L968-L979), used by [`renderMatched`](MatchGrade.cpp#L2403-L2445) and [`gradeFrame`](MatchGrade.cpp#L985-L1012).

The default build outputs the Source's alpha on every pixel, with either transform
([MatchGrade.md, section 4.3](MatchGrade.md#43-the-mask-the-alpha-and-non-finite-colours)). In the
compatibility build, a pixel that the 3D LUT grades gets alpha 0, while ungraded pixels keep the
Source's alpha and the CDL passes the Source's alpha through, as in the reference. The block applies
to every render of the table, with Transform set to 3D LUT and in Auto-analyze Per Frame, and not
to the CDL render, the exact transport or the regraining of the Pitié task. An alpha of 0
on the graded pixels breaks any compositing that follows the grade.

### 2.5 Auto Detect's frames

Code: [MatchGradeCore.cpp#L419-L471](MatchGradeCore.cpp#L419-L471).

With Pre LUT set to Auto Detect, the default build chooses the pre-LUT from the samples of every
Source reference frame, pooled, the same samples that make the domain
([MatchGrade.md, section 7](MatchGrade.md#7-auto-detect)). The reference decides from the first
Source reference frame alone, the lowest frame number of the list, in Match Graded Source and in
Match Different Clip alike: on a Source whose frame 1 is uniform in linear values over $[0, 1]$ and
whose frames 2 and 3 are uniform in Cineon code over the whole code range, it chooses linear with
the reference frames 1, 2 and 3 and log with 2 and 3 (and, with the frames swapped, log and then
linear), while the default build chooses log both times. In Match Different Clip the
Target takes no part, whether it is linear or log. The compatibility build reads the Source's first
reference frame that gives samples, in both tasks; Auto-analyze Per Frame has one frame. This
difference has no parity case, because the test harness gives each clip one image at every frame:
the core's functional test `functional_matchgrade_core` checks the Source above in both tasks. The default build pools
the frames because the choice then describes the whole sequence that the table grades, and does not
change when a frame is added before the others.

### 2.6 Non-finite samples

Code: [MatchGradeCore.cpp#L125](MatchGradeCore.cpp#L125), [MatchGradeCore.cpp#L742](MatchGradeCore.cpp#L742), [MatchGradeCore.cpp#L1272](MatchGradeCore.cpp#L1272), [MatchGradeAnalysis.cpp#L263](MatchGradeAnalysis.cpp#L263), [MatchGrade.cpp#L849](MatchGrade.cpp#L849).

The default build leaves out every sample that is non-finite in any channel of either clip, from
the domain, the splat and Match Different Clip's clouds, while $N$ still counts the region of
definition ([MatchGrade.md, section 5.1](MatchGrade.md#51-the-samples)). The compatibility build
uses them, as the reference does. Its minimum and maximum skip NaN but keep $\pm\infty$. A single
$+\infty$ Source sample therefore makes the top of the domain infinite: every finite sample lands
on the plane of index 0 in that channel, whose nodes become NaN, and every render reads that plane,
so every output pixel is NaN. A $-\infty$ Source sample makes the bottom of the domain $-\infty$,
and every node NaN. A NaN Source sample makes the nodes around it on the lowest face of its NaN channel NaN (4 for
one sample, the 2 by 2 nodes around its other two coordinates), and some of the renders with
them. A single NaN Target sample makes the whole table NaN, since the pull-push fill carries the NaN
offset through every coarse level to every node. One bad pixel in a plate should not spoil the
grade.

Two more rules of the reference were identified on its recorded runs with non-finite samples, and
the compatibility build follows them. A node whose weight is NaN, which a NaN coordinate gives, is
not trusted and stays out of the fill, but its value is NaN in every channel once the fill has run
(81 nodes on the recorded Source with NaN samples); when no node is trusted, the table is the
identity (the recorded Source with $+\infty$ samples). On a table with a non-finite value at a
node that the CDL fit uses, the fit returns the start values, with a NaN saturation and a NaN
`cdlError` (all four recorded cases), and the fit's nodes (section 2.12) include those of NaN
weight. A host may refuse a NaN parameter value (hostDemo does): the saturation or `cdlError`
then keeps its previous value, and the analysis still stores its table and sets its status line. Two cases were not measured and are not reproduced: whether a NaN node spreads into the
untrusted nodes around it, and a locked saturation on such a table. Auto Detect, whose statistic is
not identified on non-finite samples, leaves them out in both builds.

### 2.7 The border of a small region of definition

Code: [MatchGrade.cpp#L762](MatchGrade.cpp#L762).

The default build samples only the Source's region of definition, and $N$ is its pixel count. When
a reference frame's region of definition is smaller than its format, the reference gives it a
one-pixel border of black pixels, which are samples too and count in $N$, $(w + 2)(h + 2)$ for a
$w \times h$ region. The compatibility build adds the border's black samples and counts them. An
OpenFX host supplies no such border, so this block matters only for parity with the reference's
numbers on such frames: the black samples weigh on the nodes at black and stretch the domain to 0.
The border also applies to both clips' clouds in Match Different Clip and to the frame of
Auto-analyze Per Frame.

### 2.8 An empty Match Different Clip selection

Code: [MatchGrade.cpp#L2133](MatchGrade.cpp#L2133).

When the mask selects no Source or no Target sample, the default build stores the identity table
and says so in the status line
([MatchGrade.md, section 6.6](MatchGrade.md#66-what-the-iterations-converge-to)). The
compatibility build stores the reference's result. When one of the two selections is empty, as
with the Alpha mask on an opaque Source and a transparent Target, that result is a NaN table, so
that every graded pixel is NaN, and the status line says so instead of that the grade is the
identity. When both are empty, as with Inverted Alpha on an opaque Source and an opaque Target, the
reference stores no table: the compatibility build stores no analysis either, and renders
transparent black, as before any analysis (section 2.2), with a status line that says that no grade
is stored. The parity case "different clip, empty selection" checks the case of two empty
selections ([MatchGrade.md, section 14.2](MatchGrade.md#142-the-parity-tests)); the case of one,
whose NaN output the parity harness reads as unwritten pixels, has none.

### 2.9 The LAB inverse

Code: [MatchGradeCore.cpp#L1488](MatchGradeCore.cpp#L1488).

The default build converts L\*a\*b\* back to XYZ with the standard CIE inverse, $t = f^3$ when
$f \gt 6/29$ and the linear branch otherwise ([MatchGrade.md, section
6.2](MatchGrade.md#62-the-working-spaces)). The compatibility build compares $f$ itself with
$\varepsilon = 216/24389$, as the reference does: $t = f^3$ when $f \gt \varepsilon$ and
$t = (116 f - 16)/\kappa$ otherwise, with $\kappa = 24389/27$. Since the forward conversion gives
$f \gt 6/29$ exactly when $t \gt \varepsilon$, the round trip is then exact for $f \gt 6/29$ and for
$f \le \varepsilon$, and wrong only for $\varepsilon \lt f \le 6/29$, where the inverse cubes a
value that the forward conversion made on its linear branch. That is the dark or strongly coloured
range, where the two builds differ by up to 0.05 on the nodes of a LAB table (0.049 on a recorded
clip with negative pixels, with the log pre-LUT; up to 0.04 on the designed pairs).

### 2.10 The grid step of the 1D transfer

Code: [MatchGradeCore.cpp#L1509](MatchGradeCore.cpp#L1509), [MatchGradeCore.cpp#L1945](MatchGradeCore.cpp#L1945).

The default build always uses the step $(d_1 - d_0)/(M - 1)$ for the grid of each 1D transfer
([MatchGrade.md, section 6.3](MatchGrade.md#63-the-1d-transfer-and-the-iterations)). In the
reference's first iteration in RGB, with the joint range's ends rounded to float32 first,

```math
R = \mathrm{fl}_{32}\bigl(\mathrm{fl}_{32}(d_1) - \mathrm{fl}_{32}(d_0)\bigr),
\qquad
s = \mathrm{fl}_{32}\bigl(R/(M - 1)\bigr),
```

the map switches to $M + 1$ points with the step $R/M$ exactly when the float32 quotient
$\mathrm{fl}_{32}(R/s)$ exceeds $M - 1$. This test predicted all 12 known switches of first
iterations in RGB with the linear pre-LUT, with no false positive on 125 channels. The switch
depends on the rounding of the range, not on the data, and moves the top node by up to $1/M$ of the
range, an eighth at $n = 8$. The compatibility build applies the test there only: in the first
iteration, in RGB, with the linear pre-LUT. Its switched map follows the measured one: tent
histograms on the $M$ grid points, accumulated in double precision over $M + 1$ bins, then the
leftmost inverse read on $M + 1$ points and clamped at both ends. The switches of later iterations and of YUV and LAB,
whose rule is not identified, are not reproduced (section 4).

With the log pre-LUT, Match Different Clip runs in code
([MatchGrade.md, section 6.5](MatchGrade.md#65-the-log-pre-lut)), so $R$ and $s$ would be the joint
range and the step in code. On such ranges the float32 test does not predict the reference's
switch: on the one recorded pair at $n = 32$ whose switch is known, a real plate, it got 2 of the 3
channels wrong. Applied there, it moved the compatibility build's tables away from the reference's
instead of towards them: in RGB after 6 iterations, the distance (section 2.11's measure) grew from
4.6 without the switch to 65.7 with the test in the first iteration, and to 26 with the test in
every iteration. The rule that decides with the log pre-LUT is not identified, so the compatibility
build does not apply the test there, and section 4 lists that switch among the differences that no
build reproduces.

### 2.11 The histograms of the 1D transfer

Code: [MatchGradeCore.cpp#L1636](MatchGradeCore.cpp#L1636).

The default build accumulates the histograms and their cumulative sums in double precision
([MatchGrade.md, section 6.3](MatchGrade.md#63-the-1d-transfer-and-the-iterations)). The
compatibility build accumulates them in float32, as the reference does, in this order. For each
axis, each node of positive weight $w$ at grid coordinate $u$ (computed in double), with
$i = \min(\lfloor u \rfloor, M - 2)$ and $t = u - i$, has its two tent contributions $w(1 - t)$
and $`w\,t`$ computed in double and rounded to float32. The bins start at 0 in float32. First, every
node's $w(1 - t)$ is added to bin $i$, the nodes in index order; then every node's $`w\,t`$ is added
to bin $i + 1$, again in index order; each addition is rounded to float32. The inclusive cumulative
sum runs over the bins from left to right, each addition rounded to float32, and each entry is then
divided by the last one in float32. The leftmost inverse of section 6.3 reads these float32 values,
and interpolates between them in double.

This order, all the lower parts before all the upper parts, is the one that fits the measured
tables best. On the Tears of Steel pair below, it gives the same distances as adding both parts of
each node in turn. On the designed LAB pair with saturating data, the one measured case that
separates the two orders, it is the closer: 0.13 after 20 iterations, against 0.18 for the
node-by-node order, and equal after 8. On the
other designed pairs, both orders stay within $7\times 10^{-4}$, and neither is consistently the
closer. The reference's order is not identified beyond these cases.

The effect is not at rounding level. A float32 addition drops any term smaller than half a unit in
the last place of the running total. A small tail contribution survives in its own bin, whose total
is small; it is the cumulative sum that loses it. On the recorded Tears of Steel pair, whose clips
weigh 1,943,040 each, the cumulative sum near its end has a unit in the last place of 0.125, so bins
whose total is below about 0.06 add nothing to it. The sparse tail of the distribution is lost,
$F_S$ reaches 1 before the top of the grid, and the leftmost inverse then jumps across a flat top
of $F_T$. At $n = 17$, one map of the third iteration (its third axis)
moves nodes by up to 0.27 code. In double precision the same chain is well conditioned: weights
perturbed by 2 ulp move the nodes by at most $3\times 10^{-15}$.

How closely the compatibility build follows the reference's tables on that pair depends on the
number of iterations and on the table size. The sizes below are relative differences,
$|a - b|/\max(1, |b|)$, in table units, for the compatibility build as a whole (these histograms,
the grid-step switch of section 2.10 and the LAB inverse of section 2.9), with the default build's
in parentheses. At $n = 17$ with the log pre-LUT, it is within $5.3\times 10^{-5}$ after 2
iterations ($5.3\times 10^{-5}$) and $3.1\times 10^{-4}$ after 3 (0.141), and after 6 iterations
within 0.023, 0.22 and 6.5 in RGB, YUV and LAB (0.143, 17.1 and 16.15; median $4.5\times 10^{-5}$ in
RGB). With the linear pre-LUT at $n = 17$ after 6 iterations, it is closer in RGB, 0.11 (0.66),
about as far in YUV, 7.3 (7.9), and further in LAB, 460 (410). So float32 is the main cause of the
default build's departure with the log pre-LUT at $n = 17$ through about 6 iterations, and in RGB
with the linear pre-LUT, where the grid-step switch never fires on this pair at that size. Elsewhere
it is not. After 12 iterations with the log pre-LUT, the compatibility build is much further, 12
(1.65). At $n = 32$ after 6 iterations with the log pre-LUT, it is at 4.6 in RGB (4.6), 60 in YUV
(69.5) and $6.1\times 10^{5}$ in LAB (404), and with the linear pre-LUT at 33 in RGB (41.6). The
differences that remain there come from the bases and the grid-step switches that no build
reproduces (section 4), which compound from one iteration to the next. Most of these maxima sit on
nodes that hold no sample, which the 1D maps move by their extension outside the joint range
([MatchGrade.md, section 6.3](MatchGrade.md#63-the-1d-transfer-and-the-iterations)); on the trusted
nodes, the distances
are far smaller ([MatchGrade.md, section 14](MatchGrade.md#14-the-tests)). On the designed LAB pair
with saturating data, the compatibility build is within 0.051 after 8 iterations and 0.13 after 20,
where the default build departs by 2.7 and 10. The compatibility build therefore reproduces the
identified defects, not the reference's tables everywhere.

The default build keeps double precision: it is the better-conditioned computation of the same rule,
and its distances to the reference are given in
[MatchGrade.md, section 13](MatchGrade.md#13-known-limitations).

### 2.12 The CDL fit's comparison

Code: [MatchGradeCore.cpp#L1245](MatchGradeCore.cpp#L1245).

The default build fits the CDL and computes `cdlError` over the trusted nodes, those whose weight is
strictly above the threshold, the same comparison as the trust test
([MatchGrade.md, section 8](MatchGrade.md#8-the-cdl-fit)). The reference fits and computes
`cdlError` over the nodes whose weight *reaches* the threshold ($\ge$), while its trust test uses
$\gt$; the compatibility build does the same. With exact sums a weight equal to the threshold is
rare, so the two node sets almost always coincide, but one comparison everywhere means that the fit
always sees the nodes that hold their own data.

### 2.13 The CDL fit's white gate

Code: [MatchGradeCore.cpp#L1292](MatchGradeCore.cpp#L1292).

The default build fits every channel. The reference returns the start values, slope 1, offset 0 and
power 1, on a channel whose trusted values at the nodes where the channel's position is 1 (in linear
values) are all 1, that is, a grade that maps 1 to 1 there, as every pure power does. The
compatibility build reproduces the test exactly as the measurements show it: the float32 sum of
those values, accumulated in node order (here the table's storage order, red index fastest; the
measurements show that the order matters, not which order it is), is exactly the number of those
nodes. The test needs at least one trusted node at position 1, so it never fires on a domain without
a node at 1. A pure power of 2.2 is thus returned as the identity, with a `cdlError` of about 0.16 to
0.18, depending on the table, where a fit reaches 0, when that float32 sum is exact; when rounding makes it differ (a fitted
saturation that differs from 1 by $10^{-7}$ is enough), the channel is released, and the fit runs
and stops early (section 4).

### 2.14 The CDL fit's other identity returns

Code: [MatchGradeCore.cpp#L1292](MatchGradeCore.cpp#L1292).

The reference also returns the start values on two more identified triggers, which the
compatibility build reproduces; "at the start" means the free terms at slope 1, offset 0 and power
1, and the locked terms at their values:

- **a unit model value inside the range:** some trusted node with $0 \lt x \lt 1$ has the model
  value $(s x + o)^\gamma = 1$ exactly at the start, whichever term is free (with only the slope
  free, that is when $1 - o$ is a node position);
- **a black face of ones:** every trusted value at $x = 0$ is exactly 1.

A channel that one of these triggers, or the white gate of section 2.13, returns keeps its start
values while the other channels are fitted. The saturation stage is skipped only when all three
channels are returned; with one or two, the fitted channels drive it, a choice of the compatibility
build, since the reference's behaviour in that case was not measured. The compatibility build does
not reproduce the reference's fit itself, whose three-term stop rule is not identified, so its
fitted values still differ from the reference's wherever the fit runs (section 4).

### 2.15 The CDL fit with one free term

Code: [`dcstep, dcsrch, fitOneTerm`](MatchGradeCore.cpp#L959-L1206).

The default build fits the CDL to convergence
([MatchGrade.md, section 8](MatchGrade.md#8-the-cdl-fit)). The reference's fit stops earlier, by a
rule that is identified only when a single term is free, and the compatibility build reproduces
that rule there: on a channel whose slope, offset or power is the only free term, with the
saturation locked at 1, the case in which the rule was measured. The triggers of sections 2.13 and
2.14 are tested first, and the nodes are those of section 2.12. The free term $u$ starts at its
start value (slope 1, offset 0, power 1), and the cost is the channel's sum of squares

```math
F(u) = \sum_j \bigl(m(P_{j,c}) - V_{j,c}\bigr)^2,
\qquad
m(x) = \begin{cases} s x + o & \text{if } \gamma = 1 \\ \max(s x + o, 0)^{\gamma} & \text{otherwise} \end{cases},
```

in double precision, with $F = 10^{30}$ where it is not finite. Its derivative is the central
difference $F'(u) \approx \bigl(F(u + h) - F(u - h)\bigr)/(2h)$ with $h = 0.05$, not the exact
derivative. The minimisation is a one-variable quasi-Newton method with the line search of [Moré and
Thuente 1994](#ref-more1994), as MINPACK-2's `dcsrch` and `dcstep` implement it with the constants
of L-BFGS-B ([Zhu, Byrd, Lu and Nocedal 1997](#ref-lbfgsb)): sufficient decrease $10^{-3}$, curvature 0.9, interval tolerance 0.1, steps between 0
and $10^{10}$, at most 20 evaluations per line search. The first direction is $-F'$ with a first
trial step of $1/\lvert F'\rvert$, a unit move; each later direction is $`-F'\,\Delta u/\Delta F'`$,
with $\Delta u$ and $\Delta F'$ the changes over the last accepted step for which
$`\Delta u\,\Delta F' \gt  2^{-52}(\Delta F')^2`$ (steps that fail this test leave the secant as it
was), with a first trial step of 1. A line search ends with the first step that meets the two
conditions, or when `dcsrch` warns (the interval below its tolerance, a rounding limit, a step
bound), and that step is accepted. The fit has no gradient or decrease test. When a line search uses
up its 20 evaluations, or a direction is not a descent direction, the fit returns to the point where
that line search started and, if it had a secant, drops it and continues from there along $-F'$ with
a trial step of 1; without a secant, it stops and returns that point. The rule was fitted on 624
recorded one-term stops, of which the compatibility build reproduces 507 within $3\times 10^{-6}$
and 589 within $2\times 10^{-5}$; held out on 60 more grades, it reproduces 41 of the reference's
stops within $3\times 10^{-6}$ and 47 within $2\times 10^{-5}$. These are the plug-in's own figures,
on tables rebuilt from the recorded data. On one held-out grade the rebuilt table has the value 1
exactly at the position 1, so the white gate of section 2.13 fires on it and returns the start
values, where the reference's own table, which differs in the last bits, does not trigger it; the
rule itself, run on the reference's tables, reproduces 42 and 48 of the 60.
It misses where the first trial reaches a power of 0 (true powers of 0.55 to 0.95
at slopes of 0.7 and 1, by $2\times 10^{-4}$ to $1.4\times 10^{-3}$), and two other stops that
follow another rule, not identified: true powers of 0.24 and 0.25 stop at a power of 0.3333333, and
power alone on data that no CDL fits exactly can stop far from the minimum: on the parity tests'
gamma 2.2 with the power alone free, the compatibility build stops at a power of 2.2004 in red, where the
reference's fit and the default build's agree (the reference stops at 2.19952, 2.19516 and 2.20072
in red, green and blue, and the default build converges to 2.19976, 2.19538 and 2.20083), a known difference of that
build ([MatchGrade.md, section 14](MatchGrade.md#14-the-tests)). With two or three free
terms, or a free saturation, the compatibility build fits as the default build does (section 4).

The plug-in's `dcsrch` and `dcstep` are a C++ port of MINPACK-2's routines of the same names
(MINPACK-1 Project, June 1983, Argonne National Laboratory, J. J. Moré and D. J. Thuente; MINPACK-2
Project, November 1993, Argonne National Laboratory and University of Minnesota, B. M. Averick,
R. G. Carter and J. J. Moré), as distributed with [L-BFGS-B 3.0](#ref-lbfgsb), which is released
under the New BSD License (3-clause).

### 2.16 The CDL render's clamp

Code: [MatchGradeCore.cpp#L339](MatchGradeCore.cpp#L339), [MatchGradeCore.cpp#L837](MatchGradeCore.cpp#L837).

The default build renders the CDL with OpenColorIO's rule
([MatchGrade.md, section 4.5](MatchGrade.md#45-the-cdl-render)): negative values of $z_c = s_c x_c + o_c$
are clamped at 0 before the power in every channel, unless all three powers are exactly 1. The
reference decides per channel: it clamps a channel's negative values before its power unless that
channel's own power is exactly 1. The compatibility build does the same,

```math
q_c = \begin{cases} z_c & \text{if } \gamma_c = 1 \\ \max(z_c, 0)^{\gamma_c} & \text{otherwise,} \end{cases}
```

with the slope, offset, saturation and luma unchanged. The compatibility build's CDL fit uses this
per-channel rule as its model too, in place of the fixed clamp state of [MatchGrade.md, section
8](MatchGrade.md#8-the-cdl-fit), and its `cdlError` is computed with this render. The test is an
exact equality on the stored power: a fitted power of 1.0000021 is clamped. The two rules differ
only on a CDL whose powers mix exact 1s with other values, and there only in the channels of power 1
where $z_c$ is negative, which pass through unchanged in the compatibility build and become 0 in the
default build. On the five measured CDLs, this rule reproduces the reference's renders within
$6.2\times 10^{-7}$, while the default build's misses the two with mixed powers by 0.46 to 0.50. The
default build follows OpenColorIO so that an exported `.cc` renders the same there as in the
plug-in; a compatibility build's CDL differs from its own export in that case.

### 2.17 The panel of a node made by a script

Code: [MatchGrade.cpp#L1112](MatchGrade.cpp#L1112), [MatchGrade.cpp#L1302](MatchGrade.cpp#L1302).

The default build sets which parameters are shown and which can be used
([MatchGrade.md, section 1.1](MatchGrade.md#11-the-panel)) when the instance is created and on
every parameter change, whatever its reason. The states depend only on the parameter values,
so a node made by a script, and a node loaded from a project or a preset, which a host may hand
over with its values already set and no change call (Natron does, section 4), have the same panel
as a node made from the menu. The reference sets these states only once its panel has been opened.
On the measured runs, a node made by a script, headless or in the interface with its panel closed,
keeps every parameter enabled and visible, whatever its values, apart from the export controls,
which the reference's non-commercial mode keeps disabled at every step; opening its panel sets the
states,
and from then on they follow every change, a script's included, even after the panel is closed
again. They are not saved: after a reload, every node, one made from the menu included, keeps every
parameter enabled and visible, and a reloaded node whose panel is opened gets the states again
(measured on one node).

OpenFX's begin-edit action is the event closest to "a panel is open"; the change reason, by
contrast, does not tell a user from a script. The header [`ofxCore.h`](https://github.com/AcademySoftwareFoundation/openfx/blob/51de5a7e26d2e1c47c14fa28785a5216158d2199/include/ofxCore.h), in the same words in OpenFX 1.5.1, says of
`kOfxActionBeginInstanceEdit` that it "is called when an instance is *first* actively edited by a
user", when an interface is open on it, and that `kOfxActionEndInstanceEdit` "will be called when
the last editor is closed on the instance"; both actions exist in OpenFX 1.4. Of the change reason,
it gives two readings: in the instance-changed actions, `kOfxChangeUserEdited` means "the user or
host changed the instance somehow and caused a change to something, this includes undo/redos,
resets and loading values from files or presets", and at the property's definition, "the user
directly edited the instance somehow and caused a change to something, this includes undo/redos and
resets". A plug-in can rely on neither to tell a script's change from a user's.

The compatibility build therefore follows the panel, not the reason. It keeps a flag, set in
`beginEdit()`, the Support library's handler of `kOfxActionBeginInstanceEdit`. It applies the panel
states in `beginEdit()` itself, and in every `changedParam()` once the flag is set, whatever the
change's reason. It never applies them when the instance is created, nor on a change before the
first `beginEdit()`. The flag stays set after `endEdit()`, so the states keep following the changes
with the panel closed, as the reference's do; a new instance, which a reload makes, starts without
it. A node made by a script with no panel open, headless or with its panel closed, thus keeps every
parameter enabled and visible, as in the reference, with one exception: `cdlError` and Pre LUT Used
are read-only displays, disabled in both builds at every step, where the reference's script-made
node has `cdlError` enabled. The parity test of the panel records that as a known difference of the
compatibility build, with a twin that leaves `cdlError` out and passes. Against the states of the
reference's opened panel, this build is a strict expected failure before any begin-edit action, and
its twin, which sends the begin-edit action first, passes, as the default build does.
None of these states changes a render: a disabled or hidden parameter renders as it would if shown,
in both builds and in the reference. When each host sends the begin-edit action is host behaviour;
section 4 gives Natron's and the reference host's, as far as they were measured.

## 3. Saved defaults

The compatibility block of section 2.1 changes parameter defaults, and Natron saves only the values
that differ from their defaults. A node that has never been analysed, saved by one build, therefore
reads differently in the other: saved by the default build, its CDL terms are not written, and the
compatibility build reads its own defaults, slope 1, offset 1, power 0; saved by the compatibility
build, the same holds the other way. Once a node has been analysed, the fit writes every term, and
the values match in both builds unless the offset is exactly 0 or 1, or the power exactly 1 or 0,
which is common with a power locked at 1 or a linear grade fitted exactly. The caveat is accepted
because the compatibility build is meant for parity tests and special needs, not for exchanging
projects.

## 4. Differences that no build reproduces

These behaviours of the reference implementation have no compatibility block, because they depend
on a race, on the state of a host session or on the host itself, or because their rule is not
identified. The items of
[MatchGrade.md, section 13](MatchGrade.md#13-known-limitations) carry a `// NOT-REFERENCE-MATCH:`
comment and are listed there with their measured distance; the session-state and host items need
none.

- **Lost samples with several render threads.** The reference's weights lack from a few percent to
  over 80 % of the samples, by an amount that changes from one run to the next, and with one thread
  its sums are exact, which is consistent with a race. Both builds compute exact sums.
- **The stored table read once per session.** Within a session, the reference keeps rendering the
  table it first loaded: its renders do not change when only its saved state is rewritten by a
  script. Both builds render whatever the parameter holds.
- **Sticky input errors.** In a headless session, an input error stays for every later analysis,
  valid inputs included. Each analysis of both builds starts clean.
- **The render cache.** The reference's renders do not change when only its stored table changes,
  as if the table were not part of its render cache key; the plug-in's analysis lives in a
  parameter, which is part of the host's key.
- **The panel's states on each host** (section 2.17). The compatibility build reproduces the
  reference's states wherever the host sends the begin-edit action when a panel opens. In
  Natron 2.6 (the RB-2.6 branch at
  [0a91b5d](https://github.com/NatronGitHub/Natron/tree/0a91b5d7091770b276fa91e49c89ccb378ea79a7)),
  it nearly does:
  - it never sends it headless: every begin-edit starts in the interface code
    ([`Gui/NodeGui.cpp`](https://github.com/NatronGitHub/Natron/blob/0a91b5d7091770b276fa91e49c89ccb378ea79a7/Gui/NodeGui.cpp#L726), through
    [`Engine/OfxEffectInstance.cpp`](https://github.com/NatronGitHub/Natron/blob/0a91b5d7091770b276fa91e49c89ccb378ea79a7/Engine/OfxEffectInstance.cpp#L3595-L3612), once per editing
    session), so a node made by NatronRenderer or by a script in the interface with its panel closed
    gets no panel states in the compatibility build, as in the reference;
  - in the interface, it sends it when a node's panel is created open, or for a multi-instance
    child ([`Gui/NodeGui.cpp`](https://github.com/NatronGitHub/Natron/blob/0a91b5d7091770b276fa91e49c89ccb378ea79a7/Gui/NodeGui.cpp#L395-L402)), and again each time a closed panel is
    reopened, after an end-edit on closing
    ([`Gui/NodeGui.cpp`](https://github.com/NatronGitHub/Natron/blob/0a91b5d7091770b276fa91e49c89ccb378ea79a7/Gui/NodeGui.cpp#L463-L477)); on a project load, for each node whose panel
    was saved open, once that panel is created;
  - the Curve Editor, the Dope Sheet and the node graph's own edits also send it, with no panel
    open ([`Gui/CurveEditor.cpp`](https://github.com/NatronGitHub/Natron/blob/0a91b5d7091770b276fa91e49c89ccb378ea79a7/Gui/CurveEditor.cpp#L899-L901),
    [`Gui/DopeSheetHierarchyView.cpp`](https://github.com/NatronGitHub/Natron/blob/0a91b5d7091770b276fa91e49c89ccb378ea79a7/Gui/DopeSheetHierarchyView.cpp#L1117-L1119),
    [`Gui/NodeGraph25.cpp`](https://github.com/NatronGitHub/Natron/blob/0a91b5d7091770b276fa91e49c89ccb378ea79a7/Gui/NodeGraph25.cpp#L125-L127)), so in those cases the
    compatibility build sets the states without an open panel;
  - a script's `setValue` reaches the plug-in as `kOfxChangeUserEdited`, since Natron maps its own
    user, interface, script and internal reasons all to that value
    ([`Engine/OfxEffectInstance.cpp`](https://github.com/NatronGitHub/Natron/blob/0a91b5d7091770b276fa91e49c89ccb378ea79a7/Engine/OfxEffectInstance.cpp#L3283-L3302)), so a rule on the
    change reason would have treated a script's changes as the user's;
  - a project load and a preset load send no parameter change for an ordinary OpenFX node: the
    plug-in sees the loaded values when the instance is created
    ([`Engine/KnobImpl.h`](https://github.com/NatronGitHub/Natron/blob/0a91b5d7091770b276fa91e49c89ccb378ea79a7/Engine/KnobImpl.h#L3010-L3035),
    [`Engine/Node.cpp`](https://github.com/NatronGitHub/Natron/blob/0a91b5d7091770b276fa91e49c89ccb378ea79a7/Engine/Node.cpp#L1258)), which is why the default build sets the states
    there;
  - undo, redo and expression or link updates reach the plug-in as parameter changes, and follow the
    rule of section 2.17.

  On the reference host, the node's own states were measured through its Python API, headless and
  in the interface: they start when its panel is first opened, follow every change after that, a
  script's included, with the panel open or closed, and start over on a reload, a reloaded node
  getting them again when its panel is opened (measured on one node; section 2.17). Which
  OpenFX actions the reference host sends could not be measured: in the non-commercial mode used for
  the measurements, it ignores third-party OpenFX plug-ins as unsupported, so a plug-in that logs the
  actions never loads there. When it sends the begin-edit action, and which
  reason it gives a script's change, are therefore not identified, nor when other hosts send the
  begin-edit action (at creation, on selecting the node, once per editor).
- **The CDL fit's stops with more than one free term, and its divergence in LAB.** The stop for
  one free term follows the identified one-term rule, which matches most held-out stops
  (section 2.15); the stop with two or three free terms, a fourth class
  of identity returns and the LAB divergence are not identified.
- **Auto Detect's statistic.** The bulk term is not identified, and its extremes term is a float32
  rounding effect, which the plug-in does not reproduce.
- **Match Different Clip's bases beyond the 60th**, the LAB path on saturating data, the
  first iteration's grid-step switch with the log pre-LUT, where the float32 test of section 2.10
  mispredicts and the rule is not identified, the grid-step switches of later iterations and of YUV
  and LAB (section 2.10), the residuals at the lowest nodes with the log
  pre-LUT on clips with clamped or sparse code tails
  ([MatchGrade.md, section 13](MatchGrade.md#13-known-limitations)), and the alignment's
  estimator, which the plug-in replaces with its own.

## Sources of the measurements

The figures that this document gives for the reference implementation come from black-box renders
of it: synthetic pairs, recorded clips and real plates analysed and rendered through its public
scripting interface, headless and in its interface, with the outputs compared numerically. Those
renders and their scripts are not published. The behaviours that the parity tests cover are checked
in both builds by the cases of `tests/nuke/cases/MatchGrade.py` and by
`tests/nuke/test_matchgrade_panel.py` ([MatchGrade.md, section 14](MatchGrade.md#14-the-tests)),
and the compatibility build's states of section 2.17 also by the ctest
`functional_matchgrade_hostdemo`, which checks them when it is run by hand with
`MATCHGRADE_NX_COMPAT=1` against a compatibility build, since no CI job makes one, and Auto
Detect's frames of section 2.5 by the ctest `functional_matchgrade_core`, which checks the
compatibility build's rule when the build is configured with `MATCHGRADE_NX_COMPAT` defined (no CI
job makes one) and the default build's otherwise; the others have no check in the repository, for the reasons that [MatchGrade.md, section
14.4](MatchGrade.md#144-what-the-parity-tests-do-not-cover) gives. The compatibility build's own
figures of section 2.15 were computed with that build on tables rebuilt from the recorded data.
Natron's begin-edit and change-reason behaviour (section 4) comes from Natron's sources, at the
commit linked there.

## References

- <a id="ref-lbfgsb"></a>C. Zhu, R. H. Byrd, P. Lu and J. Nocedal, "Algorithm 778: L-BFGS-B, FORTRAN
  routines for large scale bound constrained optimization", ACM Transactions on Mathematical
  Software 23(4), pp. 550–560, 1997, [doi:10.1145/279232.279236](https://doi.org/10.1145/279232.279236);
  the software, [L-BFGS-B 3.0](https://users.iems.northwestern.edu/~nocedal/lbfgsb.html), New BSD
  License (3-clause). [↩ §2.15](#215-the-cdl-fit-with-one-free-term)
- <a id="ref-more1994"></a>J. J. Moré and D. J. Thuente, "Line Search Algorithms with Guaranteed
  Sufficient Decrease", ACM Transactions on Mathematical Software 20(3), pp. 286–307, 1994.
  [doi:10.1145/192115.192132](https://doi.org/10.1145/192115.192132).
  [↩ §2.15](#215-the-cdl-fit-with-one-free-term)
- <a id="ref-tos"></a>Tears of Steel, (CC) Blender Foundation |
  [mango.blender.org](https://mango.blender.org), under the
  [Creative Commons Attribution 3.0 licence](https://creativecommons.org/licenses/by/3.0/).
  [↩ §2.3](#23-the-log-extension-outside-the-domain)
