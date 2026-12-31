# LensDistortion's lens analysis: specification

## TL;DR

The Analysis tab of LensDistortion finds the coefficients of a lens from the image itself. The user draws a few lines
over things that are straight in the scene and presses Solve, and the plug-in finds the coefficients that make these
lines straight. Three planned additions will read the image, to detect a filmed chart, move drawn points onto the
nearest edge, or find the lines without any drawing: they only add to the same list of lines or refine it.

## Summary

A lens is free of distortion when it shows straight things straight. This gives a way to measure distortion without
knowing anything about the scene: take curves of the image that should be straight, and look for the coefficients that
straighten them all at once. The user, or a detector, gives the curves as polylines on one or several frames. The
solver minimises how far their points are from straight lines, in pixels of the original image, and gives one set of
coefficients, an error for each line, and the list of the coefficients that the lines don't determine.

The method only sees whether lines are straight, which sets its limits. It can't measure a shift, a rotation, a scale
or a change of perspective, since they keep straight lines straight. It learns nothing from a line through the center of
the lens, which stays straight whatever the radial distortion. And it says little about a part of the image without
lines, so long lines near the edges are worth the most. With 8 such lines of 7 points, clicked to half a pixel in an HD
image, the correction is right to 0.55 pixel on average over the image.

The design follows the data. The lines are in one hidden text parameter, with their frame numbers. The solver, which
makes no host call, turns them into coefficients, which are ordinary parameters of the plug-in: the renders never look
at the lines. The viewer overlay is where lines are drawn, moved, deleted and judged. Detection adds lines to the same
list, so that solving, editing and rejecting work the same on drawn and detected lines.

## Introduction

LensDistortion corrects a plate, or puts its distortion back on finished work, once the coefficients of its lens are
known. They usually come from another application, or from trial and error. This document specifies the analysis that
finds them, precisely enough to implement and test each part from it. The lens models and the renders are described in
[LensDistortion, IDistort and STMap: warping an image through a map](Distortion.md), which also explains
[how the solver works](Distortion.md#how-the-solver-works). This document says what the solver must do and what it needs
for each model, and doesn't repeat that explanation.

The document goes from the user to the pixels. Section 1 describes the workflows, section 2 the parameters and
section 3 the tools of the viewer. Section 4 specifies the solver, and section 5 what it solves for each lens model.
Section 6 gives the storage of the lines and what is asked of the host. The next three sections read the image:
section 7 detects a chart, section 8 snaps points to edges, and section 9 finds the lines of an ordinary shot. They come
after the solver because they only produce lines for it. Section 10 gives the tests with their expected numbers, and
section 11 the known limits.

Not everything here exists yet:

| Part | Sections | State |
|---|---|---|
| Drawing lines, Solve, Reject, Reset, several frames | 1 to 4, 6 | implemented |
| Solve, for all the models of the Model list | 5 | implemented |
| Detect, for a filmed chart | 7 | to come |
| Snap to Edge | 8 | to come |
| Find Lines | 9 | to come |

Sections 7 to 9 describe parameters and behaviour that the plug-in doesn't have. Their numeric settings marked with †
are starting values: they were chosen by reasoning or on synthetic images, and the implementation must confirm them on
photographs and update this document.

A few words are used throughout. A *line* is a polyline of *points* that should be straight. *Distorted* positions are
those of the original image, *undistorted* ones those of the corrected image. The format is $W \times H$ pixels, $M$ is
the larger of the two, and the *half-width* is $M/2$, 960 pixels in HD. The *default model* is the first one of the
Model list, with the coefficients K1 and K2.

### Previous work

The plumb-line method is as old as close-range photogrammetry. Devernay and Faugeras [[1]](#ref-1) made it automatic:
they detect edges, cut them into segments, find the distortion that straightens the segments, and repeat the last two
steps, since a segment is easier to recognise on a corrected image. Section 9 follows them. Santana-Cedrés et al.
[[2]](#ref-2) alternate in the same way, but find the lines with a Hough transform that has a distortion parameter,
and refine two radial coefficients and the center. The solver here takes the same kind of lines, but
measures the distances in the original image, handles more models, and says which coefficients the lines determine.

The other family of methods films a chart of known geometry. Zhang's method [[3]](#ref-3) uses several views of a plane,
and also gives the focal length and the position of the camera, which LensDistortion doesn't need. Its accuracy depends
on the detection of the corners, for which there are specialised detectors [[4]](#ref-4), [[5]](#ref-5),
[[6]](#ref-6). Section 7 also detects a chart, but uses only the fact that its rows, columns and diagonals are
straight: the chart may be of any size, tilted, or partly out of the frame.

## 1. What the user does

**Lines on an ordinary shot.** The user connects the plate, opens the Analysis tab, chooses the tool Add Line, and
clicks along the edge of a building, a door or a kerb: three points or more, from one end to the other. Enter ends the
line. After four to eight lines spread over the image, Solve sets the coefficients. With Direction set to Undistort, the
default, the viewer then shows the corrected image, with the lines straight over it. A red line is one that doesn't fit.
The user moves or deletes it, or presses Reject to delete all the red lines, and presses Solve again.

**A filmed chart.** The user connects a shot of a checkerboard, a dot chart or a line grid taken with the same lens and
settings, presses Detect, then Solve. The node is then copied to the shot, or its coefficients linked.

**Several frames.** Lines may be on several frames. All of them are used together and give one set of coefficients,
which is not animated: it is the same lens. This helps when no single frame has straight things everywhere, or when a
small chart is filmed in several places. A lens that changes during the shot, by a zoom or a focus pull, is not
supported.

**Using the result.** Direction set to Undistort corrects the plate, a copy of the node set to Distort puts the
distortion back on the finished work, and Output Mode set to STMap gives a map for the STMap plug-in.

```mermaid
flowchart LR
    A["Plate or filmed chart"] --> B["Draw lines"]
    A -.-> C["Detect, or Find Lines"]
    B --> D[("Lines, by frame")]
    C -.-> D
    D --> E["Solve"]
    E --> F["Coefficients, error of each line"]
    F --> G{"Red lines?"}
    G -- yes --> H["Edit or Reject"]
    H --> D
    G -- no --> I["Undistort, Distort or STMap"]
```

The dotted arrows are the parts that read the image. They lead to the same list of lines as the drawing, so everything
to the right of it is common.

## 2. Parameters

Code: [`LensAnalysis.cpp`](LensAnalysis.cpp).

The parameters are on a second page, Analysis, which Natron shows as a tab. They exist only in version 5 of the plug-in.
None is animated, and none makes the host render again (`kOfxParamPropEvaluateOnChange` is 0): the output changes only
through the coefficients that Solve and Reset write.

| Label (name) | Type, default | Range | What it does |
|---|---|---|---|
| Tool (`analysisTool`) | choice, Select | Select, Add Line, Add Point, Remove Point | What the pen does in the viewer (section 3) |
| Show Lines (`analysisShow`) | boolean, on | | Off: nothing is drawn, and the pen and the keys are left to the host |
| Clear Frame (`analysisClearFrame`) | button | | Deletes the lines of the current frame |
| Clear All (`analysisClearAll`) | button | | Deletes all the lines, also those that can't be read |
| Solve Center (`analysisSolveCenter`) | boolean, on | | Off: the center of the distortion keeps its value. Disabled for a model without a center to solve |
| Solve (`analysisSolve`) | button | | Fits the coefficients (sections 4 and 5) |
| Reject (`analysisReject`) | button | | Deletes the lines whose error is above Threshold, on all the frames |
| Threshold (`analysisThreshold`) | double, 10 | 0 and up, slider 0 to 20 | The largest error of a good line, in pixels of the source |
| Reset (`analysisReset`) | button | | Sets the coefficients that Solve finds to their defaults and clears the error and Result. Keeps the lines |
| Solve Error (`analysisError`) | double, 0, disabled | | The RMS distance of the points to their straight lines after the last Solve, in pixels of the source |
| Result (`analysisResult`) | string, empty: a label on Natron, a disabled field on the other hosts | | What the last Solve did |
| HiDPI (`hidpi`) | boolean, off | | Draws the overlay twice as large, for the hosts that don't say how dense the screen is |
| Lines (`analysisLines`) | string, empty, secret | | The lines (section 6) |

Pixels of the source are those of the image at full resolution, with its pixel aspect ratio: an error along $x$ on an
anamorphic plate counts in stored pixels, not in square ones.

Natron also shows Tool, Show Lines and Solve in a toolbar above the viewer. Natron 2.5 repeats the first parameter of a
toolbar in place of the others, so it gets Tool alone.

**When the buttons are enabled.** The host doesn't tell the plug-in when the current frame or the errors change, so the
buttons follow only what the plug-in knows. Clear Frame is enabled when there are lines on any frame, and Reject after a
solve, while there are lines. Solve is enabled when the lines can be enough for the model. A line of $m$
points brings $m - 2$ measurements, since two points always make a straight line. Solving $P$ coefficients needs at
least two lines of three points or more, and

```math
\sum_{j \,:\, m_j \ge 3} (m_j - 2) \;\ge\; P .
```

Lines of two points are drawn thinner, ignored by Solve, and never rejected. Solve is also enabled when the text of the
lines can't be read, so that pressing it says why.

**What the buttons write.** Each button is one undo step. Solve writes the coefficients, Solve Error and Result. A
coefficient that has keys loses them and gets the value. The solver searches from the current coefficients and from the
defaults, and keeps the best solution, so values set by hand can help but don't harm, and a second press gives
practically the same answer. Reject deletes all the lines above Threshold at once and doesn't solve: the user presses
Solve again. A line that the model folds has an infinite error, and is rejected.

**Messages.** An error is shown with `sendMessage`, begins with "Solve: ", and leaves the coefficients alone. Everything
else goes to Result, which doesn't interrupt the work. Result is made of short sentences, with what the user should know
before trusting the solution first:

```text
1 line is off by more than 10 px.
Uncertain value: Center x.
7 lines on 1 frame, error 5.52 px.
Largest error: 12.36 px, frame 1, (338, 446) to (1771, 553).
```

The last two are always there. They give the lines used and their error, then the least straight line, above Threshold
or not, by its frame and its ends in pixels of the original image. A single point that is off by less than Threshold can
spoil the correction, and its line usually has the largest error. A value is *uncertain* when others make the lines
about as straight. It may then be far from that of the lens, and from its default, and only more lines tell (section
4.3). When no correction is found, Result says "No valid correction found.", "The errors are those of the current
coefficients.", then the least straight line in the same way, and the lines are drawn in the colour of these errors.
Solve Error is then that of the current coefficients too, over the lines that they don't fold, since a parameter can't
be infinite.

Natron shows Result as a label, which doesn't wrap, so each sentence is on a line of its own, and a long list of uncertain
values takes several. The other hosts show a text field with a single line.

Result and Solve Error describe the last Solve. They don't change with Model or Lens, which would add an undo step,
while the colours of the lines do. These are the messages, and the sentences that begin Result when they apply, in this order:

| Case | Where | Text |
|---|---|---|
| Not enough points (Solve pressed by a script) | error | N more points are needed for this model, with at least two lines of three points or more. |
| No solution without a fold | error | no valid correction found. Check that each line follows something straight, and that the model fits this lens. Result tells which line is the least straight. |
| The text of the lines is damaged | error | the lines saved in this node are damaged. Press Clear All, and draw them again. |
| The text comes from a later version | error | the lines were saved by a later version of this plug-in, which is needed to use them. |
| Lines above Threshold | Result | 1 line is off by more than 10 px. |
| Fewer than 4 lines used | Result | Few lines: draw more, near the edges of the image. |
| No distortion seen, all the lines through the center | Result | Lines through the center don't show distortion. Draw some near the edges of the image. |
| No distortion seen, otherwise | Result | The lines are already straight. |
| Coefficients that the lines don't determine | Result | Uncertain value: Center y. |
| The same, with an anamorphic lens, 3DE Classic or a 3DE4 anamorphic model | Result, after it | Oblique lines help to tell them. |
| Lines edited after a solve | Result, alone | Lines changed since the last solve. |

The sentence on the uncertain values is left out when one of the two "no distortion" messages is there, since that one
explains it.

## 3. Drawing in the viewer

Code: [`LensLinesOverlay.h`](LensLinesOverlay.h) for the geometry, without host calls, and
[`LensAnalysis.cpp`](LensAnalysis.cpp) for the overlay.

**Where the lines are shown.** Points are always stored at their distorted position. With Direction set to Distort, the
overlay draws them there. With Undistort, the output is the corrected image: a stored point $d$ is drawn at its
undistorted position $u(d)$, and the position of the pen goes through the inverse map before it is stored. After a good
solve, the lines on the screen are straight and still lie on what they were drawn over. Between two points, the segment
is cut every 20 screen pixels in the original image, and each cut goes through the map, so the line shows its real bend.
A point without an undistorted position is not drawn, and a click without a distorted position is ignored. This includes
the black area around an image that a strong distortion folds, where the inverse may find a position beyond the fold. If
one of the points of a move has none, no point moves.

**The pen.** A point is under the pen when it is within 6 screen pixels along both axes, and a segment when it is within
6 screen pixels. A point wins over a segment, and the nearest one wins.

| Tool | Action | Effect |
|---|---|---|
| Add Line | click | Starts a line on this frame, or adds a point at the end of the line being drawn |
| | press, drag, release | The point goes where the button is released |
| | click on the first or last point of a line, when none is being drawn | Goes on with that line, from that end |
| | second click of a double click | Nothing |
| Select | click on a point, or on a segment | Selects the point, or the whole line, alone |
| | Shift + click | Adds it to the selection, or takes it out |
| | drag a point or a segment | Moves the whole selection |
| | drag from an empty place | Selects the points inside the rectangle; with Shift, adds them |
| | click on an empty place | Selects nothing |
| Add Point | click on a segment | Inserts a point there; a drag moves it |
| Remove Point | click on a point | Deletes it and joins its neighbours. A line left with one point is deleted |

On a host with a selection rectangle of its own (Natron), a press on an empty place is left to the host, which then
gives its rectangle to the plug-in. On a frame without lines, that press is left to every host.

**The keys** work while Show Lines is on. A key that does nothing is left to the host.

| Key | Effect |
|---|---|
| Enter, Return, Escape | Ends the line being drawn. The next click starts another one |
| Escape during a drag | Cancels it |
| Delete, Backspace | While a line is being drawn, removes its last point; else deletes the selected points, and the lines left with one point |
| Ctrl or Cmd + A, with the tool Select | Selects all the lines of the frame |

Changing the tool or the frame also ends the line being drawn. Changing the frame clears the selection, so that no edit
touches a line that isn't shown.

**Undo.** Each click that adds or deletes a point, each drag, each deletion and each button is one undo step. During a
drag, the overlay draws its own copy of the lines, and the parameter is written once, when the button is released,
between `paramEditBegin` and `paramEditEnd`. Selecting and ending a line are not undo steps.

**What is drawn.** Only the lines of the current frame are shown. A line is white before a solve, green if its error is
at most Threshold, and red above it; selected points and segments are yellow. The errors are computed again with the
current coefficients at each draw, so a moved line changes colour at once. Points are squares of 5 screen pixels, 9 for
the point under the pen; lines are 1.5 pixels wide, 0.75 for a line of two points. A thin white segment joins the end of
the line being drawn to the pen. The error of the line under the pen is written next to it, such as "1.8 px", or "beyond
a fold" if the model folds the image there.

The same function draws with OpenGL and with the DrawSuite, as the other overlays of these plug-ins do. The rectangle
overlay that LensDistortion already has takes the pen first, but only where its rectangle is shown.

## 4. The solver

Code: [`LensSolve.h`](LensSolve.h), [`LensSolve.cpp`](LensSolve.cpp).
[How the solver works](Distortion.md#how-the-solver-works) explains the method: the distance, the cost, the derivatives,
the searches, what is refused as a fold, when there is no visible distortion, and which coefficients are not determined.
This section gives what it leaves out: what the other parts of the analysis rely on, the settings, and what to expect
from the lines that a user draws.

### 4.1 The errors

Every tolerance and error of the analysis is the same distance: the smallest move in the original image, in pixels of the
source, that puts a point on the straight line of its polyline, to the first order. The error of a line is its root mean
square over the points of the line, and Solve Error that over all the points used. Section 9 cuts chains of edges with
the same distance.

The solver needs only the map of a model, not its derivatives, so a new model needs nothing more than its map and its
entry in section 5, with the default and the range $s_p$ of each coefficient.

### 4.2 The settings

| Setting | Value |
|---|---|
| Size of the problem | at most 20 coefficients, solved as a dense system |
| Damping | the diagonal is multiplied by $1 + \lambda$; $\lambda = 10^{-3}$ at first, divided by 10 after a good step, multiplied by 5 after a bad one |
| Degrees of freedom in the estimate of the noise | at least 1 |

The other settings are with the method, in Distortion.md.

### 4.3 What to expect

A small error says that the lines are straight, not that the coefficients are right: many corrections straighten a few
lines about equally well.

| Lines | What happens |
|---|---|
| All through the center, or already straight | The defaults, and Result says why |
| One line | K1 and a coordinate of the center are mixed: Solve is disabled |
| Two or three lines | Solved, with the "few lines" remark: the noise is hardly averaged |
| All horizontal | Solved for a spherical lens: 0.8 pixel on average with 8 lines clicked to 0.5 pixel |
| Only horizontal and vertical, with an anamorphic lens | The asymmetric terms are not determined, see below |
| In one corner of the image | The correction is extrapolated elsewhere: 5.6 pixels on average with 7 lines clicked to 0.5 pixel, and 2.6 pixels with Solve Center off if the lens is centered |

The horizontal and vertical lines of an anamorphic lens are the case to know. To the first order, a horizontal line at
$y$ bends by $`y\,(k_1 + a_y)\,x^2`$ and a vertical one at $x$ by $`x\,(k_1 + a_x)\,y^2 / q`$, so that $k_1$ and the
asymmetric terms compensate each other. With 8 such lines clicked to 0.5 pixel, the correction is wrong by 5.7 pixels on
average, and by 0.77 pixel with two oblique lines more. The curvatures of 3DE Classic and the terms of the 3DE4
anamorphic models also need oblique lines. The user documentation must ask for at least two of them with these models and
with an anamorphic lens, and for lines near the edges in all cases.

## 5. What is solved for each model

Code: [`LensModels.h`](LensModels.h), [`LensModels.cpp`](LensModels.cpp).

The solver knows nothing of the models. For each one, the plug-in gives it a [`Problem`](LensSolve.h): the list of the
coefficients, each with its current value, its default, its scale $s_p$ and its stage, and a function that builds the
model from their values. The other parameters keep the values that the user set, for one of two reasons. Some are affine
maps of the corrected image, which lines can't see at all: Scale in the default model, Squeeze-X and Squeeze-Y, and the
cylindric terms. The others change the distortion too, but are known from the lens and the camera, and a few lines would
mix them up with the coefficients. Squeeze is one of these: in the default model, it divides the distortion along $x$,
and Squeeze at 2 instead of 1 moves the image by 9 pixels (with the anamorphic lens of the first table of section 10.2),
once the best change of perspective is taken out. So these parameters must be right before Solve.

In the table, `0`, `1` and `2` are the stages. The center is not solved with Solve Center off, which removes 2 from $P$;
the models without a center in the table ignore Solve Center.

| Model | Stage 0 | Stage 1 | Stage 2 | Kept | $P$ |
|---|---|---|---|---|---|
| Default, Spherical | `k1` | `k2` | `center` | | 4 |
| Default, Anamorphic | `k1` | `k2`, `asymmetricDistortion` | `center` | Squeeze, Twist, Scale | 6 |
| PFBarrel | `pfC3` | `pfC5` | `pfP` | Squeeze | 4 |
| 3DE Classic | `tde4_Distortion` | `tde4_Curvature_X`, `tde4_Curvature_Y`, `tde4_Quartic_Distortion` | lens center offset | Anamorphic Squeeze, camera | 6 |
| 3DE4 Radial Standard Degree 4 | `tde4_Distortion_Degree_2` | `tde4_Quartic_Distortion_Degree_4` | `tde4_U_Degree_2`, `tde4_V_Degree_2`, `tde4_U_Degree_4`, `tde4_V_Degree_4` | lens center offset, Cylindric Direction and Bending, camera | 6 |
| 3DE4 Radial Fisheye Degree 8 | `tde4_Distortion_Degree_2`, lens center offset | `tde4_Quartic_Distortion_Degree_4`, `tde4_Degree_6`, `tde4_Degree_8` | | camera | 6 |
| 3DE4 Anamorphic Standard Degree 4 | `tde4_Cx02_Degree_2`, `tde4_Cy02_Degree_2` | the 8 other `tde4_Cx…`, `tde4_Cy…` up to degree 4 | lens center offset | Lens Rotation, Squeeze-X and Y, camera | 12 |
| 3DE4 Anamorphic Degree 6 | `tde4_Cx02_Degree_2`, `tde4_Cy02_Degree_2` | the 16 other `tde4_Cx…`, `tde4_Cy…` up to degree 6 | lens center offset | camera | 20 |
| PanoTools | `pt_a`, `pt_b`, `pt_c` | | `pt_d`, `pt_e` | g, t | 5 |

The lens center offset is `tde4_lens_center_offset_x_cm` and `tde4_lens_center_offset_y_cm`. The camera is the field of
view, the filmback, the focal length and the pixel aspect ratio. In the Radial Standard model, the lens center offset is
kept because it does almost the same as U and V of degree 2, up to a change of perspective.

The defaults are 0, except `pfP`, which is 0.5. The scales $s_p$ are:

| Coefficients | $s_p$ |
|---|---|
| `k1`, `k2`, `pfC3`, `pfC5`, `tde4_Distortion`, `tde4_Distortion_Degree_2`, the 3DE4 anamorphic `Cx02` and `Cy02`, `pt_a`, `pt_b`, `pt_c` | 1 |
| Terms that compensate the first coefficient: `asymmetricDistortion`, `tde4_Curvature_X` and `Y`, the 3DE4 anamorphic `Cx22` and `Cy22`. Terms that act like a center: `tde4_U…` and `tde4_V…` | 0.1 |
| 3DE coefficients of degree 4, 6 and 8, U and V excepted | 0.3 |
| Center: 0.2 half-width, in the unit of each parameter | see below |

With $w_f$ and $h_f$ the filmback in centimetres and $\Delta_x$, $\Delta_y$ the width and height of the field of view
(right minus left, top minus bottom), 0.2 half-width is

- 0.2 for each coordinate of `center`;
- $0.1 M / W$ and $0.1 M / H$ for `pfP`;
- $`0.1\, M w_f / (W \Delta_x)`$ and $`0.1\, M h_f / (H \Delta_y)`$ for the lens center offset;
- $0.1 M$ for `pt_d` and `pt_e`.

Two models need care.

**The fisheye** bends lines even with all its coefficients at 0, by its projection, which is around the lens center. If
the center came last, as for the other models, the first stages would make up for a wrong center with the coefficients,
and often end against a fold. So the center is solved from the first stage. With focal lengths from 0.38 to 1 cm on the
default filmback, 58 sets of exact lines and 290 with a noise of 0.5 pixel are all solved this way. With the center
last, the search in stages misses 5 of the exact ones and 25 of the others, and only the search with all the
coefficients at once finds them.

Its polynomial applies after the projection, to a radius $R$ that would be 1 at the corner of the image without the
projection, and that reaches 5 for a wide lens. The coefficient of $R^n$ then changes the image up to $5^n$ times more
than in the other models, so its scale is divided by $\bar R^n$, where $\bar R$ is the largest $R$ on the format, at
least 1 and at most 5. When the center is solved, $\bar R$ is that of a centered lens: with the current center, which
Solve changes, a second Solve would have other scales, and another answer. With Solve Center off, $\bar R$ is that of the
center that the user gave.

The projection is not defined at 90 degrees from the axis and beyond, and the model limits $R$ to 5 there: $u$ doesn't
move along the radius, so $\det J$ is 0. The check for folds leaves these positions out (see
[How the solver works](Distortion.md#how-the-solver-works)), else a lens that sees 180 degrees could not be solved. A line
with a point there gives no solution.

**PanoTools** gives the distorted position from the undistorted one, so $u(d)$ comes from the Newton solver of
`undistortConverged`. Its result is within $3 \cdot 10^{-4}$ pixel of the exact inverse, and varies smoothly enough for
the differences that give $J$. Where it fails, the step is refused, like a fold. Its three coefficients are solved
together from the first stage: `pt_b` alone folds the image of a strong barrel distortion, which `pt_a` prevents.

Hand-drawn lines can determine the models of 12 and 20 coefficients only if they go in several directions; a detected
chart is the usual source of their lines. Result says which values are uncertain.

## 6. Storage, version and hosts

### 6.1 The text of the lines

Code: [`LensLines.h`](LensLines.h), [`LensLines.cpp`](LensLines.cpp).

The lines are in one string parameter, `analysisLines`, rather than in a pair of parameters per point: a detected chart
has about 800 points on each frame, and one edit is then one change.

```
1 F 12 H 3 404 800 704 820 1004 808.5 D 4 ... F 40 H 5 ...
```

- `1` is the version of the format.
- `F` and a frame number start the lines of a frame. The number may be fractional or negative, as OFX times may be.
- `H` (drawn by hand) or `D` (detected) starts a line, followed by its number of points, at least 1, and their `x y`.
- Positions are canonical coordinates at full resolution, in the original image. They don't depend on the proxy scale,
  and the pixel aspect ratio is in them: the solver gets $x$ divided by it.
- Numbers have at most 3 decimals, no exponent, and the decimal point of the C locale. Since the frame number is rounded
  too, a line is on the frame $t$ when its number is within 0.001 of $t$.
- Only digits, spaces, `.`, `-` and these three letters are used: some hosts give the dollar sign and square brackets a
  meaning in strings.
- No lines give an empty text.

800 points take about 13 KB. The text is read as a whole: any mistake, such as a wrong count, a NaN or a missing number,
makes it *damaged*, which gives no lines, and never a crash or an allocation larger than the text. The text is kept, since
it may be repaired by hand: Solve, and a click of Add Line, only say "The lines saved in this node are damaged. Press
Clear All, and draw them again.".

**A new version of the format** is needed for any change that this reader would refuse or misread, such as another
letter. A reader that meets a higher version gives no lines, leaves the text as it is, and refuses to draw over it until
Clear All is pressed, with the message "The lines of this node were saved by a later version of this plug-in. To draw
others in their place, press Clear All first.". A writer uses the lowest version that can express its lines. Versions
already released are always read.

### 6.2 The plug-in's version

The parameters are added to version 5 of LensDistortion, which has not been released, so its number doesn't change. The
obsolete versions 2 to 4 don't get them. The renders are the same with and without lines.

### 6.3 What is asked of the host

Drawing and solving read no image. The later parts do, and the OpenFX specification says where they may: in
`kOfxActionRender`-like actions, and "in the `kOfxActionInstanceChanged` and `kOfxActionEndInstanceChanged` actions with
a `kOfxPropChangeReason` of `kOfxChangeUserEdited`" [[7]](#ref-7). A button gives that reason, and the overlay doesn't:
when it writes a parameter, the reason is `kOfxChangePluginEdited`. So everything that reads the image is behind a
button.

Reading another frame than the current one also needs temporal access, which the host must have and the plug-in must ask
for, on its descriptor and on the clip. LensDistortion doesn't ask for it, and must for Every N Frames of section 7. A
host may cache a plug-in with temporal access differently, so this change is measured on Natron before it is made.

| The host lacks | Effect |
|---|---|
| Overlays | Lines can't be drawn. Solve still works on lines set by a script, and so will Detect |
| The DrawSuite (OFX 1.4) | The OpenGL overlay is used |
| OpenGL overlays | The DrawSuite overlay is used |
| A viewer toolbar | The tool is chosen in the Analysis page |
| Keys in overlays | A line ends by a change of tool, and points are deleted with Remove Point |
| Labels that change | Result is a text field, disabled |
| The progress suite | No progress bar, and Detect and Find Lines can't be cancelled |
| Temporal access | Only the current frame can be read |

## 7. Detecting a chart

*To come.* The button Detect finds the points of a filmed chart and links them into lines. The *detected* lines of the
frames that it reads are replaced, and the drawn ones stay, since they are the user's work.

### 7.1 Parameters

They go in the Analysis page before Solve Center:

| Label (name) | Type, default | Range | What it does |
|---|---|---|---|
| Chart (`analysisChart`) | choice, Checkerboard | Checkerboard, Dots, Lines | What to look for |
| Spacing (`analysisSpacing`) | double, 0 | 0 and up, slider 0 to 200 | The smallest distance between neighbouring points, in pixels of the source. 0: found automatically |
| Sensitivity (`analysisSensitivity`) | double, 0.5 | 0 to 1 | Higher finds weaker points, and more false ones |
| Frames (`analysisFrames`) | choice, Current Frame | Current Frame, Every N Frames | Every N Frames: the current frame, then every N frames after it, to the end of the source |
| N (`analysisFrameStep`) | integer, 5 | 1 and up | The step, enabled with Every N Frames |
| Detect (`analysisDetect`) | button | | Enabled with a connected Source |

Detect is one undo step, for all the frames. It shows its progress, and a cancel changes nothing. Result says
"Detected 391 points, 56 lines on 1 frame.". If no frame gives a line, the error is "Detect: no chart found. Try another
Spacing or Sensitivity.", and nothing changes.

### 7.2 Method

The detector takes a luminance image and gives lines. It makes no host call, so that it is tested alone.

1. **Image.** Fetch the Source at the frame and full resolution, over its format. Take the Rec. 709 luminance of the
   pixel values, 0 for a NaN, and for a float image the square root of its positive part, so that highlights don't
   dominate. The pixel $(i, j)$ has its center at $(i + \tfrac12, j + \tfrac12)$.
2. **Smoothing** with a Gaussian of standard deviation $\sigma_g$, in pixels, which gives $g$. For a checkerboard,
   $\sigma_g = 3$. For dots and lines, $\sigma_g$ must be about the size of the mark: with a Spacing $S$, it is
   $0.175 S$ for dots† and $0.1 S$ for lines†; without, the steps 3 to 6 run with $\sigma_g$ = 3, 6, 12 and 24, and the
   result with the most points in its lattice is kept.
3. **Candidates.** With $H$ the Hessian of $g$, computed with central differences, a checkerboard corner is a local
   maximum of $-\sigma_g^4 \det H$ where it is positive (a saddle). A dot, or the crossing of two thin lines, is a local
   maximum of $\sigma_g^4 \det H$ where $\det H$ is positive, with $`\mathrm{tr}\, H`$ positive for a dark mark and
   negative for a light one: both signs are tried, and the one with the most points in its lattice is kept. A local
   maximum is taken over a square of half-side $\max(8, S/2)$ pixels. It is kept if it is above $`0.4 \cdot 0.04^{\,s}`$
   times the 95th percentile of all the local maxima, for a Sensitivity $s$: 0.08 times at the default.
4. **Subpixel position.** The gradient of the local quadratic vanishes at $\delta = -H^{-1} \nabla g$ from the pixel.
   The point is dropped if a coordinate of $\delta$ is over 2 pixels.
5. **Axes.** Among the 8 nearest neighbours of a point, find the pairs that are opposite: directions within 15° of
   opposite, and lengths within 35 % of the longer one. The pair with the smallest sum of lengths gives the first axis,
   and the next one whose direction is at more than 25° from it gives the second. A point with one pair has one axis.
6. **Lattice.** Two points are linked when each names the other. On a checkerboard, the angles
   $\tfrac12 \mathrm{atan2}(2 g_{xy}, g_{xx} - g_{yy})$ of two linked saddles must also differ by 90°, within 30°†,
   since the corners alternate. On all the charts, the axes of two linked points must have directions within 20°† and
   lengths within 25 %† of each other. Walk the largest connected set from one of its points and give integer
   coordinates to each point, one step along an axis for each link. A point that gets two different coordinates is
   dropped, and so are the links to it. A set of fewer than 12 points is no chart.
7. **Lines.** The rows and the columns of the lattice with at least 4 points are lines. So are its diagonals, up to 8 in
   each of the two directions: the longest ones, spread evenly.

The diagonals are what makes a chart useful for an anamorphic lens. When the chart faces the camera squarely, its rows
and columns are horizontal and vertical, and they don't determine the asymmetric terms (section 4.3), however many they
are. The points of a diagonal are as straight in the scene as those of a row, and they cost no detection. The table
gives the map error (section 10) with a square-on chart of 15 by 9 points, each off by 0.05 pixel, on average over 6
draws:

| Model | Rows and columns | 2 diagonals each way | 8 each way | Rows and columns, chart turned by 15° |
|---|---|---|---|---|
| Default, Anamorphic | 1.1 px | 0.031 px | 0.032 px | 0.034 px |
| 3DE4 Anamorphic Standard Degree 4 | 9.8 px | 0.065 px | 0.051 px | 0.095 px |
| 3DE4 Anamorphic Degree 6 | 18 px | 0.18 px | 0.10 px | 0.19 px |

These numbers come from a Python model of the solver. The first lens is the anamorphic one of the first table of section
10.2. The Degree 4 lens has Cx02, Cy02, Cx22, Cy22 = 0.08, 0.06, 0.02, -0.015, then Cx04, Cy04, Cx24, Cy24, Cx44, Cy44 =
0.01, 0.008, 0.004, -0.003, 0.002, 0.001, and a lens center offset of (0.02, -0.015) cm. The Degree 6 lens adds Cx06,
Cy06, Cx26, Cy26, Cx46, Cy46, Cx66, Cy66 = 0.004, 0.003, 0.001, -0.001, 0.001, 0.0005, 0.0005, 0.0002.

### 7.3 What was measured

A prototype of steps 2 to 5 and of the rows and columns was run on synthetic HD images, with squares of 80 pixels,
K1 = -0.12, K2 = 0.02, and a noise of 0.01 for a contrast of 0.8 unless stated:

| Image | Points found | Median position error | Map error after Solve |
|---|---|---|---|
| Checkerboard | 391 of 391 | 0.028 px | 0.005 px |
| Checkerboard, blur of 2 px, noise of 0.05 | 391 of 391 | 0.069 px | 0.011 px |
| Checkerboard, tilted | 508 of 508 | 0.017 px | 0.007 px |
| Checkerboard, tilted, lens off center | 518 of 518 | 0.018 px | 0.007 px |
| Dots of radius 20 px, $\sigma_g$ = 14 | 364 of 376 | 0.053 px | 0.018 px |
| Lines 5 px wide, $\sigma_g$ = 8 | 364 of 376 | 0.031 px | 0.015 px |

The missing points are at the border. With $\sigma_g$ = 3 on the lines, the false points outnumber the true ones, so the
scale matters.

On photographs, these steps are not enough. On four images of 640 by 480 pixels of a board held by hand (`left01.jpg`,
`left02.jpg`, `left03.jpg` and `left12.jpg` of the OpenCV samples), the prototype finds 130 to 180 points for 54 inner
corners, and the false ones spoil the solution. The checks of step 6 are there for this, and were not tried. They must
be settled on photographs before Detect is released.

A chart that covers a quarter of the image also says little about its corners. With good lines on these four
photographs, the solver's correction is 2.3 pixels RMS and 13 pixels at worst from the calibration that OpenCV publishes
for this camera, whose distortion reaches 57 pixels. The user documentation must ask to fill the frame with the chart.

## 8. Snapping points to edges

*To come.* A click is good to about a pixel, and an edge can be located to about a tenth, so moving the points onto the
edges improves the result more than any change to the solver. The button Snap to Edge (`analysisSnap`) does it for the
lines with a selected point, or for all the lines of the current frame if nothing is selected. It is a button because
the image can't be read from the overlay (section 6.3). It is one undo step, enabled with a connected Source and lines.
It moves the points of drawn lines only, and Solve is pressed after it.

For each point $d$ of a line:

1. The direction $t$ of the line at $d$ is that from the point before to the point after, or to the only neighbour at an
   end. The normal is $\nu$, perpendicular to $t$ in the original image, in pixels.
2. The luminance of section 7.2, step 1, is sampled at $`d + a\,\nu + b\,t`$ with a bilinear filter, for
   $a = -7, -6, \dots, 7$ and $b = -2, \dots, 2$ pixels, and averaged over $b$, which gives $f(a)$.
3. The contrast is $e(a) = \lvert f(a + 1) - f(a - 1) \rvert / 2$ for $\lvert a \rvert \le 6$, and $a^\ast$ its largest
   value.
4. The edge is clear if $\lvert a^\ast \rvert \le 5$, if $e(a^\ast)$ is at least 1.5† times any other local maximum of
   $e$, and if it is at least 0.01†. If not, the point stays where it is.
5. The parabola through the three samples around $a^\ast$ gives the position, and the point moves by
   $`(a^\ast + \epsilon)\,\nu`$:

```math
\epsilon = \frac{e(a^\ast - 1) - e(a^\ast + 1)}{2 \left( e(a^\ast - 1) - 2 e(a^\ast) + e(a^\ast + 1) \right)} .
```

All the moves are computed from the positions before the button, so that they don't depend on the order. A thin bright
or dark line has two edges of the same contrast: the 1.5 rule leaves its points where they were clicked. Result says
"Moved 18 of 21 points to an edge.".

## 9. Finding the lines

*To come.* The button Find Lines (`analysisFindLines`) makes the method automatic on a shot with buildings or rooms,
after [[1]](#ref-1). It reads the frames chosen by Frames and N (section 7.1), detects their edges once in the original
images, then alternates between cutting the edges into straight segments and solving.

### 9.1 The edges

The edge detector is specified separately. It is written from the literature [[8]](#ref-8) and not from existing code.
What Find Lines needs from it is this interface:

- **Input:** the luminance of section 7.2, step 1, as a float image with its size.
- **Output:** a list of chains. A chain is an ordered list of points in pixels, with the center of the pixel $(i, j)$ at
  $(i + \tfrac12, j + \tfrac12)$, and a flag for a closed one. Two consecutive points are at most 2 pixels apart, a
  chain doesn't branch, and an edge gives one chain, not one for each of its sides.
- **Accuracy:** better than 0.1 pixel RMS on a clean straight edge. The detector of [[1]](#ref-1) has 0.05 pixel without
  noise and 0.3 pixel at a signal to noise ratio of 18 dB.
- **Behaviour:** the same input gives the same output, and there is no host call.

### 9.2 The loop

```mermaid
flowchart TD
    A["Edges, once, in the original images"] --> S["Stage: first coefficient"]
    S --> B["Cut the edges into straight segments, with tolerance T"]
    B --> C["Solve on the segments"]
    C --> D["Lower T from the noise of the segments"]
    D --> E{"RMS error settled?"}
    E -- no --> B
    E -- yes --> F{"Last stage?"}
    F -- no --> G["Next stage: more coefficients"]
    G --> B
    F -- yes --> H["Longest segments become detected lines, last Solve"]
```

**Stages.** The first radial coefficient (stage 0 of section 5) is solved alone until the loop settles, then with the
center, then all the coefficients. With all of them from the start, the lines that are not straight in the scene could
lead the solution away while they are still there. With Solve Center off, the second stage is skipped. The other
coefficients keep their current values, and the first round starts from the current coefficients.

**Cutting.** The points of each chain go to their undistorted positions with the current coefficients. A piece is
accepted as a segment if no point is farther than $T$ from the straight line through its two ends, with the distance of
section 4.1; else it is cut at the farthest point, and its two parts are tried in turn. Consecutive segments that would
be accepted as one are joined. Then 5 points are dropped at each end of a segment, since smoothing rounds the corners,
and a segment shorter than the length $L$ is dropped.

**The first values** of [[1]](#ref-1) are 0.4 pixel and 60 pixels, for images of 640 by 480 pixels. Both must grow with
the image, because the bend of a line does: $`T_0 = 0.4\, M / 640`$ and $`L = 60\, M / 640`$, that is 1.2 and 180 pixels
in HD. If $T_0$ stayed at 0.4 pixel in HD, a horizontal line near the border would be cut into pieces of 160 pixels with
K1 = -0.12, all too short, whereas 1.2 pixels gives pieces of 277 pixels.

**Tightening.** Before the correction, $T$ must allow for the curvature that the distortion gives to a good line. After
it, only the noise of the edges is left. So after each solve, with the distances $r$ of all the points of the segments
to their fitted lines,

```math
T \leftarrow \min\left( T,\; \max\left( T_{\min},\; \kappa \cdot 1.4826 \cdot \mathrm{median} \lvert r \rvert \right) \right),
\qquad \kappa = 5^\dagger, \quad T_{\min} = 0.25^\dagger \text{ pixel} .
```

The factor 1.4826 makes the median of a Gaussian noise its standard deviation. $\kappa$ is large because a segment is
refused for its worst point: with 1000 points of independent Gaussian noise, at least one is beyond 3 standard
deviations in 93 % of the segments, beyond 4 in 6 %, and beyond 5 in less than 0.1 %. $T_{\min}$ is $\kappa$ times 0.05
pixel, the accuracy of the detector of [[1]](#ref-1). $T$ never grows, also from one stage to the next.

**The end.** A stage settles when the RMS of $r$ changes by less than 1 %† from one round to the next, or after 20
rounds. The RMS and not the sum of squares is compared, since the number of points changes between rounds.

Each round does two things that a single pass can't. Lines that the distortion had broken into pieces become one long
segment, which says more about the distortion. And curves that had passed as straight under the first tolerance are
dropped.

### 9.3 The result

The 100 longest segments become detected lines. They replace the detected lines of these frames, as in section 7. Each
is reduced to at most 20 points, by averaging as many groups of consecutive points of equal size: this keeps the text
short and the noise low, and the bend within a group is negligible. A last Solve, on these lines and the drawn ones,
sets the coefficients, Solve Error and Result, in the same undo step. Reject then removes the segments that follow real
curves. If a round has too few segments to solve, the error is "Find Lines: not enough straight edges found. Draw lines
instead.", and nothing changes. Progress and cancel are as for Detect.

## 10. Tests and expected numbers

### 10.1 How a correction is judged

Comparing coefficients is too strict, because K1 and K2 compensate each other, and comparing positions is too, because
lines can't see a change of perspective. The *map error* is what is left: undistort a grid of $17 \times 11$ positions
over the format with the coefficients found and with the true ones, fit the homography that best takes one set of
positions to the other, and take the RMS of the distances that remain, in pixels.

The test lines are straight segments in the corrected HD image, in half-widths from the center of the format, each
sampled at 7 evenly spaced points that are then distorted with the true coefficients, down to the rounding.

- `borders8`: horizontal from $x = -0.92$ to $0.92$ at $y = \pm 0.5, \pm 0.25$, and vertical from $y = -0.5$ to $0.5$ at
  $x = \pm 0.92, \pm 0.5$.
- `oblique2`: from $(-0.9, -0.5)$ to $(0.6, 0.5)$, and from $(-0.6, 0.5)$ to $(0.9, -0.5)$.
- `lines12`: `borders8`, and the same at $y = \pm 0.38$ and $x = \pm 0.7$.

The noise is Gaussian, independent along $x$ and $y$.

### 10.2 The solver

`functional_lensdistortion_solve` runs without a host. Unless stated, the lens is spherical, with K1 = -0.12, K2 = 0.02
and Center = (0.06, -0.04). With `--print`, it prints the measured values.

| Case | Measured | Bound |
|---|---|---|
| `borders8`, exact | coefficients within 3.6e-6, map error 8e-5 px | 1e-4, 0.01 px |
| `borders8`, noise of 0.5 px, 20 draws | map error 0.42 px on average, 0.79 px at worst; Solve Error 0.405 px | 0.75 px, 1.5 px, 0.39 ± 0.06 px |
| the same, 200 draws (not in the test) | 0.55 px on average, 1.27 px at worst | |
| 4 lines of `borders8`, or 8 horizontal lines, or 3 points per line, exact | map error under 3e-4 px | 0.01 px |
| 4 lines with 2 points | the same values as without them | equal |
| Half of the lines on another frame | the same values, within 7e-9 | 1e-6 |
| K1 = -0.35, K2 = 0.05, centered | map error 4e-5 px | 0.05 px |
| K1 = 0.1, K2 = 0.03, centered | map error 1.2e-7 px | 0.01 px |
| No distortion; or 8 lines through the center, exact and with noise | the defaults, with the right reason | 1e-5; 0.05 |
| `lines12` with a noise of 0.2 px, and an arc with a sag of 80 px | the arc has an error of 23.5 px, the others 0.95 to 6.6 px; map error 14 px | above 10 px, under 10 px |
| the same after Reject at the default Threshold and Solve | map error 0.22 px | 0.4 px |
| `lines12` with a noise of 0.2 px, one point off by 30 px | its line has the largest error; map error 6.2 px, and 0.22 px without that line | 0.3 px without it |
| Solve again; from other values, right, wrong, folded or NaN | the same values, within 8e-9 | 1e-5 |
| Lines that only a fold straightens | no solution | |
| A lens with a fold 26 pixels wide between the positions where the searches look for folds | no solution | |
| Two values that fit the lines equally well, to 0.01 pixel | the one closer to the default, from any start | 0.01 |
| Anamorphic, Asymmetric = (0.03, -0.02), `borders8`, exact | map error 0.041 px; Asymmetric not determined | 0.1 px |
| the same with `oblique2` | map error 4e-5 px; all determined | 0.01 px |
| the same with `oblique2`, noise of 0.5 px, 20 draws | map error 0.77 px on average, 1.61 px at worst | 1 px, 2.5 px |

The arc and its good lines show both sides of Reject. The arc bends the solution, so the lines near it get an error of
several pixels too, and a much lower Threshold would delete some of them with it. A milder curve can stay under the
default, and Threshold must then be lowered.

`functional_lensdistortion_models` does the same for each model, with 7 points per line. The lines are `borders8` with
`oblique2`, and for the two 3DE4 anamorphic models `lines12` with six oblique lines. The format is HD, or 1828 by 1556
pixels with a pixel aspect ratio of 2 where the table says "scope". Exact lines must give a map error under 0.001 pixel.
The bounds below are on the mean and the worst map error of 20 draws with a noise of 0.5 pixel, in pixels.

| Model and true coefficients | Mean | Worst |
|---|---|---|
| Spherical, scope: K1 = -0.06, K2 = 0.01, Center = (0.06, -0.04) | 0.4 | 0.85 |
| Anamorphic, scope: the same, Asymmetric = (0.02, -0.01), and Squeeze = 2, Twist = 3 given | 0.6 | 1.25 |
| PFBarrel: C3 = 0.1, C5 = -0.02, Center = (0.53, 0.46) | 0.32 | 0.6 |
| 3DE Classic: Distortion 0.1, Curvature 0.02 and -0.015, Quartic 0.02, offset (0.02, -0.015) | 0.76 | 1.25 |
| Radial Standard: degree 2: 0.1, U 0.01, V -0.008; degree 4: 0.02, U 0.004, V 0.003 | 0.46 | 0.95 |
| Fisheye: degree 2: -0.03, degree 4: 0.01, offset (0.02, -0.015) | 1.1 | 3 |
| Fisheye, focal length 0.5 cm: degree 2: 0.01, offset (-0.03, 0.03); map error over the middle 60 % of the format | 0.15 | 0.35 |
| Anamorphic Standard Degree 4, coefficients below | 0.95 | 1.75 |
| Anamorphic Degree 6, coefficients below | 1.8 | 3.4 |
| PanoTools, scope: a = 0.005, b = -0.02, c = 0.005, d = 30, e = 20 | 0.33 | 0.6 |
| PanoTools, strong barrel distortions, d = -14, e = -5: (a, b, c) = (0.01, -0.06, 0), (0.005, -0.05, 0.005) and (0.0189, -0.0927, 0.0182) | 1.5 | 4.3 |

The Degree 4 lens has Cx02, Cy02, Cx22, Cy22 = 0.08, 0.05, 0.02, -0.01, then Cx04, Cy04, Cx24, Cy24, Cx44, Cy44 = 0.01,
0.01, 0.005, -0.004, 0.003, 0.002, and the offset of the Classic one. The Degree 6 lens adds Cx06 = 0.003 and Cy66 =
0.002. With `borders8` alone, the Degree 4 solution must say that some coefficients are not determined. Another Degree 6
lens, with `borders8` and `oblique2`, has two minima: the Solve Error must be under 0.001 pixel, where the search in
stages alone ends at 0.5 pixel. A fisheye of 0.38 cm, whose projection ends inside the format, must also be solved, with
a Solve Error under 0.01 pixel. The test also checks the number of coefficients $P$ of each model, with and without the
center, and that each model distorts in the same way when the bottom left corner of the format isn't (0, 0).

### 10.3 The other tests of drawing and solving

- **Text** (`functional_lensdistortion_lines`): a round trip in several locales, 800 points, and damaged texts, cut at
  each character or with one character replaced: refused or read, never a crash.
- **Overlay geometry** (`overlay_geometry.cpp`) and **overlay** (`overlay_host.cpp`), on a fake host: hits, insertions,
  deletions, moves, the mapping of Undistort, one undo step for each edit, colours, keys left to the host.
- **hostDemo** (`hostdemo_solve.py`), for each model: lines read in the STMap of a known lens, on an image with a pixel
  aspect ratio of 16/15, are given to a new instance, and Solve is pressed. The coefficients must be right to 1e-3, and the new
  STMap to 0.05 pixel. A mistake in the units or in the direction of the map fails here.
- **Natron**, in Natron-Tests: draw two lines, drag a point, delete a line, undo and redo each, solve, undo the solve,
  the same on the corrected image, then save and load the project.

### 10.4 The tests of the later parts

- **Detect**, without a host: the images of section 7.3, generated by the test. At least 95 % of the points, no false
  point in the lattice, a median error under 0.1 pixel, and a map error under 0.05 pixel, 0.1 pixel for the noisy one.
  For an anamorphic lens and a square-on checkerboard, a map error under 0.1 pixel, which fails without the diagonals.
  An image without a chart gives no line. On the four photographs, no false point and at least 40 of the 54 corners†.
- **Snap to Edge**: points displaced by up to 3 pixels from a synthetic step edge, blurred by 1 pixel, with a noise of 1
  % of its contrast, end within 0.1 pixel RMS of it. Points on a uniform image and on a thin line don't move.
- **Find Lines**: a synthetic scene of 20 straight edges and 3 arcs, with K1 = -0.12 and K2 = 0.02. An edge that the
  first round breaks is one segment in the last; $T$ never grows; an arc that passes the first round is dropped; the map
  error is smaller than after one round, and under 0.3 pixel†.
- **hostDemo** presses each button on a generated image and reads the coefficients in its report.

## 11. Known limits

- **A small error doesn't prove a good correction**, mostly where there are no lines. The list of the coefficients that
  are not determined and the "few lines" remark help, but only lines near the edges of the image fix it.
- **The model may not fit the lens.** Then the error stays well above the accuracy of the clicks, on all the lines.
  Another model must be tried by hand: the plug-in doesn't choose one.
- **A good set of lines may have no solution**, rarely: with 300 random lenses of each model, one of PanoTools and one
  of Radial Standard were not found, with exact lines as with a noise of 0.5 pixel.
- **One lens for all the frames.** A zoom or a focus pull needs one node for each setting.
- **A long text.** Detected charts on many frames make a parameter of 13 KB for each frame or more. Its effect on
  saving, undo and dragging was not measured.
- **Pixels that are not square** weigh the errors along $x$ and $y$ differently, as section 2 says.

## References

- <a id="ref-1"></a>[1] F. Devernay and O. Faugeras, "Straight lines have to be straight", Machine Vision and
  Applications, 13(1):14-24, 2001. <https://doi.org/10.1007/PL00013269>, open access:
  <https://inria.hal.science/inria-00267247>. Sections 3.2, 3.3 and 3.5. ↩ [Previous work](#previous-work),
  [§9](#9-finding-the-lines)
- <a id="ref-2"></a>[2] D. Santana-Cedrés, L. Gómez, M. Alemán-Flores, A. Salgado, J. Esclarín, L. Mazorra and L.
  Álvarez, "An Iterative Optimization Algorithm for Lens Distortion Correction Using Two-Parameter Models", Image
  Processing On Line, 6:326-364, 2016. <https://doi.org/10.5201/ipol.2016.130> ↩ [Previous work](#previous-work)
- <a id="ref-3"></a>[3] Z. Zhang, "A flexible new technique for camera calibration", IEEE Transactions on Pattern
  Analysis and Machine Intelligence, 22(11):1330-1334, 2000. <https://doi.org/10.1109/34.888718> ↩
  [Previous work](#previous-work)
- <a id="ref-4"></a>[4] A. Geiger, F. Moosmann, O. Car and B. Schuster, "Automatic camera and range sensor calibration
  using a single shot", IEEE International Conference on Robotics and Automation, 3936-3943, 2012.
  <https://doi.org/10.1109/ICRA.2012.6224570> ↩ [Previous work](#previous-work)
- <a id="ref-5"></a>[5] S. Bennett and J. Lasenby, "ChESS – Quick and robust detection of chess-board features",
  Computer Vision and Image Understanding, 118:197-210, 2014. <https://doi.org/10.1016/j.cviu.2013.10.008> ↩
  [Previous work](#previous-work)
- <a id="ref-6"></a>[6] A. Duda and U. Frese, "Accurate Detection and Localization of Checkerboard Corners for
  Calibration", British Machine Vision Conference, 2018. <http://bmvc2018.org/contents/papers/0508.pdf> ↩
  [Previous work](#previous-work)
- <a id="ref-7"></a>[7] The OpenFX specification, "Image Effect Clips", in
  [`ofxImageClip.rst`](https://github.com/AcademySoftwareFoundation/openfx/blob/main/Documentation/sources/Reference/ofxImageClip.rst).
  ↩ [§6.3](#63-what-is-asked-of-the-host)
- <a id="ref-8"></a>[8] R. Grompone von Gioi and G. Randall, "A Sub-Pixel Edge Detector: an Implementation of the
  Canny/Devernay Algorithm", Image Processing On Line, 7:347-372, 2017. <https://doi.org/10.5201/ipol.2017.216> ↩
  [§9.1](#91-the-edges)
