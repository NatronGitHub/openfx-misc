# LensDistortion's lens analysis: specification

## TL;DR

The Analysis tab of LensDistortion finds the coefficients of a lens from the image itself. The user draws a few lines
over things that are straight in the scene and presses Solve, and the plug-in finds the coefficients that make these
lines straight. Two other buttons read the image and make the lines themselves: Detect, from a filmed chart, and Find
Lines, from the straight edges of an ordinary shot. A third one, Snap to Edge, moves drawn points onto the nearest edge.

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
settings, chooses the Chart, presses Detect, then Solve. The node is then copied to the shot, or its coefficients
linked. The chart should fill the image up to its edges, in one frame or over several.

**Find Lines on an ordinary shot.** On a shot with long straight edges, buildings or a room, the user presses Find
Lines, which makes the lines and solves. The lines are then there to be judged as if they were drawn: a red one probably
follows something curved, and lines drawn by hand can be added where the image has few.

**Several frames.** Lines may be on several frames. All of them are used together and give one set of coefficients,
which is not animated: it is the same lens. This helps when no single frame has straight things everywhere, or when a
small chart is filmed in several places. A lens that changes during the shot, by a zoom or a focus pull, is not
supported.

**Using the result.** Direction set to Undistort corrects the plate, a copy of the node set to Distort puts the
distortion back on the finished work, and Output Mode set to STMap gives a map for the STMap plug-in.

```mermaid
flowchart LR
    A["Plate or filmed chart"] --> B["Draw lines"]
    A --> C["Detect, or Find Lines"]
    B --> D[("Lines, by frame")]
    C --> D
    D --> E["Solve"]
    E --> F["Coefficients, error of each line"]
    F --> G{"Red lines?"}
    G -- yes --> H["Edit or Reject"]
    H --> D
    G -- no --> I["Undistort, Distort or STMap"]
```

Detect, Find Lines and Snap to Edge read the image. They lead to the same list of lines as the drawing, so everything to
the right of it is common. Find Lines also solves, which the diagram leaves out.

## 2. Parameters

Code: [`LensAnalysis.cpp`](LensAnalysis.cpp).

The parameters are on a second page, Analysis, which Natron shows as a tab. They exist only in version 5 of the plug-in.
None is animated, and none makes the host render again (`kOfxParamPropEvaluateOnChange` is 0): the output changes only
through the coefficients that Solve, Find Lines and Reset write.

| Label (name) | Type, default | Range | What it does |
|---|---|---|---|
| Tool (`analysisTool`) | choice, Select | Select, Add Line, Add Point, Remove Point | What the pen does in the viewer (section 3) |
| Show Lines (`analysisShow`) | boolean, on | | Off: nothing is drawn, and the pen and the keys are left to the host |
| Clear Frame (`analysisClearFrame`) | button | | Deletes the lines of the current frame |
| Clear All (`analysisClearAll`) | button | | Deletes all the lines, also those that can't be read |
| Chart, Spacing, Sensitivity, Frames, N, Detect, Find Lines, Snap to Edge | | | Lines and points from the image (section 7.1) |
| Solve Center (`analysisSolveCenter`) | boolean, on | | Off: the center of the distortion keeps its value. Disabled for a model without a center to solve |
| Solve (`analysisSolve`) | button | | Fits the coefficients (sections 4 and 5) |
| Reject (`analysisReject`) | button | | Deletes the lines whose error is above Threshold, on all the frames |
| Threshold (`analysisThreshold`) | double, 10 | 0 and up, slider 0 to 20 | The largest error of a good line, in pixels of the source |
| Reset (`analysisReset`) | button | | Sets the coefficients that Solve finds to their defaults and clears the error and Result. Keeps the lines |
| Solve Error (`analysisError`) | double, 0, disabled | | The RMS distance of the points to their straight lines after the last Solve or Find Lines, in pixels of the source |
| Result (`analysisResult`) | string, empty: a label on Natron, a disabled field on the other hosts | | What the last of Solve, Detect, Find Lines and Snap to Edge did |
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

**What the buttons write.** Each button is one undo step. Solve writes the coefficients, Solve Error and Result. Detect
writes the lines and Result, and Find Lines writes all of these. A coefficient that has keys loses them and gets the
value. The solver searches from the current coefficients and from the defaults, and keeps the best solution, so values
set by hand can help but don't harm, and a second press gives practically the same answer. Reject deletes all the lines
above Threshold at once and doesn't solve: the user presses Solve again. A line that the model folds has an infinite
error, and is rejected.

**Messages.** An error is shown with `sendMessage`, begins with the name of the button, as in "Solve: ", and leaves the
coefficients alone. Everything else goes to Result, which doesn't interrupt the work. Result is made of short sentences,
with what the user should know before trusting the solution first:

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

Result describes the last of Solve, Detect, Find Lines and Snap to Edge, and Solve Error the last solve. They don't
change with Model or Lens, which would add an undo step, while the colours of the lines do. These are the messages, and
the sentences that begin Result when they apply, in this order:

| Case | Where | Text |
|---|---|---|
| Not enough points (Solve pressed by a script) | error | N more points are needed for this model, with at least two lines of three points or more. |
| No solution without a fold | error | no valid correction found. Check that each line follows something straight, and that the model fits this lens. Result tells which line is the least straight. |
| The text of the lines is damaged | error | the lines saved in this node are damaged. Press Clear All, and draw them again. |
| The text comes from a later version | error | the lines were saved by a later version of this plug-in, which is needed to use them. |
| Lines above Threshold | Result | 1 line is off by more than 10 px. |
| Fewer than 4 lines used | Result | Few lines: draw more, near the edges of the image. |
| No distortion seen, all the lines through the center | Result | Lines through the center don't show distortion. Draw some near the edges of the image. |
| 4 lines or more, in less than a quarter of the image | Result | The lines cover a small part of the image: add some elsewhere. |
| No distortion seen, otherwise | Result | The lines are already straight. |
| Coefficients that the lines don't determine | Result | Uncertain value: Center y. |
| The same, with an anamorphic lens, 3DE Classic or a 3DE4 anamorphic model | Result, after it | Oblique lines help to tell them. |
| Lines edited after a solve | Result, alone, or after "Detected …" (section 7.1) or "Moved …" (section 8) | Lines changed since the last solve. |

The part of the image that the lines cover is the area of the box around all the points used, on all the frames, over
that of the format. Section 4.3 says what this sentence is worth. The sentence on the uncertain values is left out when
one of the two "no distortion" messages is there, since that one explains it.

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
6 screen pixels. A point wins over a segment, and the nearest one wins. Two lines may have a point at the same place, for
two sides of a window for instance. The pen then takes the point that is selected, or else that of a line with a selected
point, or else that of the line that was drawn first: to move or delete the point of the other line, click one of its
segments first. A line of one point has no segment, so its point goes before all these: a click of Add Line goes on with
it, and Remove Point deletes it. An edit of one line doesn't change the other.

| Tool | Action | Effect |
|---|---|---|
| Add Line | click | Starts a line on this frame, or adds a point at the end of the line being drawn |
| | press, drag, release | The point goes where the button is released |
| | click on the first or last point of a line, when none is being drawn | Starts a line exactly there, with a point of its own, which doesn't follow a drag |
| | click on the only point of a line that was ended there | Goes on with that line |
| | second click of a double click | Nothing |
| Select | click on a point, or on a segment | Selects the point, or the whole line, alone |
| | Shift + click | Adds it to the selection, or takes it out |
| | drag a point or a segment | Moves the whole selection |
| | drag from an empty place | Selects the points inside the rectangle; with Shift, adds them |
| | click on an empty place | Selects nothing |
| Add Point | click on a segment | Inserts a point there; a drag moves it |
| Remove Point | click on a point | Deletes it and joins its neighbours. A line left with one point is deleted |

To make a line longer, insert a point near its end with Add Point, then drag the end with Select.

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

Lines in a small part of the image fit it well, with a small error and often no uncertain value, and say little about the
rest. Result warns when the box around the points is less than a quarter of the format. This was set on 2000 random
charts of every size, whose points have a noise of 0.05 pixel, solved for the default model. Of the 77 corrections that
are wrong by more than 2 pixels without an uncertain value, 70 get the warning, and so do 17 % of those that are right to
1 pixel. With a limit of a half, all the wrong ones would get it, and 63 % of the right ones too. The sentence is not a
measure of the error: it says where to add lines. On other random charts, it came on 24 of 61 wrong corrections: lines over 25
to 35 % of the image, which get no warning, can still give an error of several pixels.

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

Drawing and solving read no image. Detect, Find Lines and Snap to Edge do, and the OpenFX specification says where they
may: in `kOfxActionRender`-like actions, and "in the `kOfxActionInstanceChanged` and `kOfxActionEndInstanceChanged`
actions with a `kOfxPropChangeReason` of `kOfxChangeUserEdited`" [[7]](#ref-7). A button gives that reason, and the
overlay doesn't: when it writes a parameter, the reason is `kOfxChangePluginEdited`. So everything that reads the image
is behind a button.

Reading another frame than the current one also needs temporal access, which the host must have and the plug-in must ask
for, on its descriptor and on the clip. Version 5 of LensDistortion asks for it, for Every N Frames of section 7, where
the host supports it. Its renders still read only the current frame, and `getFramesNeeded` keeps its default, which says
so.

| The host lacks | Effect |
|---|---|
| Overlays | Lines can't be drawn. Solve still works on lines set by a script, and so do the buttons that read the image |
| The DrawSuite (OFX 1.4) | The OpenGL overlay is used |
| OpenGL overlays | The DrawSuite overlay is used |
| A viewer toolbar | The tool is chosen in the Analysis page |
| Keys in overlays | A line ends by a change of tool, and points are deleted with Remove Point |
| Labels that change | Result is a text field, disabled |
| The progress suite | No progress bar, and the buttons that read the image can't be cancelled |
| Temporal access | Only the current frame can be read |
| Images in a button press | Detect, Find Lines and Snap to Edge refuse to run on DaVinci Resolve, which gives garbage there (see [README-hosts.txt](../README-hosts.txt)). Lines drawn by hand are solved as elsewhere |

## 7. Detecting a chart

Code: [`LensChart.cpp`](LensChart.cpp), and [`LensSource.cpp`](LensSource.cpp) for the image.

The button Detect finds the points of a filmed chart and links them into lines. The *detected* lines of the frames that
it reads are replaced, even those that the user has edited since, and the drawn ones stay, since they are the user's
work.

### 7.1 Parameters

They are in the Analysis page, before Solve Center:

| Label (name) | Type, default | Range | What it does |
|---|---|---|---|
| Chart (`analysisChart`) | choice, Checkerboard | Checkerboard, Dots, Lines | What to look for |
| Spacing (`analysisSpacing`) | double, 0 | 0 and up, slider 0 to 200 | The smallest distance between neighboring points, in pixels of the source. 0: all the sizes are tried |
| Sensitivity (`analysisSensitivity`) | double, 0.5 | 0 to 1 | Higher finds weaker points, and more false ones. Find Lines and Snap to Edge use it too (section 9.1) |
| Frames (`analysisFrames`) | choice, Current Frame | Current Frame, Every N Frames | Every N Frames: the current frame, then every N frames after it |
| N (`analysisFrameStep`) | integer, 5 | 1 and up, slider 1 to 50 | The step, enabled with Every N Frames |
| Detect (`analysisDetect`) | button | | Enabled with a connected Source |
| Find Lines (`analysisFindLines`) | button | | Section 9. Enabled with a connected Source |
| Snap to Edge (`analysisSnap`) | button | | Section 8. Enabled with a connected Source and lines drawn by hand |

Every N Frames stops at the last frame of the Source, or at that of the timeline if it comes first. Only the current
frame is read when the host gives no access to the others, and when the Source has no end and the host doesn't say where
the timeline ends.

Detect doesn't solve: the user looks at the lines first. It is one undo step for all the frames. It shows its progress
before each frame, and a cancel, which is also seen inside a frame, changes nothing. Result says "Detected 522 points,
126 lines on 3 frames.", or "on 2 of 3 frames" if one shows no chart, and then "Lines changed since the last solve." if
there was one.

| Case | Error |
|---|---|
| No frame shows a chart | Detect: no chart found. Check Chart, or try another Spacing or Sensitivity. |
| There is no image at any of the frames | Detect: the source has no image here. |
| No Source (a script pressed the button) | Detect: connect the source first. |
| DaVinci Resolve (section 6.3) | Detect: this host does not give the image of the source to a button press. Draw lines instead. |
| The text of the lines can't be read | that of Solve (section 2) |

After an error, no parameter has changed.

### 7.2 Method

The detector takes a luminance image and gives lines. It makes no host call, so that it is tested alone. It looks for
marks one by one, links those that the image shows to be neighbors, and keeps what forms a grid. The lengths below are
in pixels, and the constants are at the top of [`LensChart.cpp`](LensChart.cpp#L52-L76).

1. **Image.** The Source is fetched at the frame and at the render scale of the action, over its format. The image is
   the Rec. 709 luminance of the pixel values. For a float image, which is most often linear, it is the square root of
   the positive part, so that highlights don't dominate. The pixel $(i, j)$ has its center at
   $(i + \tfrac12, j + \tfrac12)$. The detector takes a NaN or infinite pixel as 0. The positions found go to pixels of the source at full
   resolution. When the host attaches a transform to the image, the detector works on the image as it is, and the
   transform is applied to the positions.
   Bars and borders around the picture are left out first, as for Find Lines (section 9.1), since their sides would
   move the marks nearby.
2. **Smoothing** with a Gaussian of standard deviation $\sigma$, which gives $g$. With a Spacing $S$, $\sigma$ is that
   of step 7. Without one, the steps 3 to 6 run at several scales, in the order below, and a scale is preferred to the
   previous ones if it gives 10 % more points. A scale above a sixth of the smaller side of the image is skipped. For a
   large $\sigma$, the image is first averaged by blocks so that $\sigma$ is less than 6 pixels, which saves time.

   | Chart | $\sigma$ tried, in pixels |
   |---|---|
   | Checkerboard | 3, 1.5, 6 |
   | Dots, Lines | 3, 4.2, 6, 8.5, 12, 17, 24, 34, 48, 2.1, 1.5 |

   Two crossings of lines are linked only if they are more than $7 \sigma$ apart, so the smallest scale sets a limit to
   a line grid. Without a Spacing, lines less than about 11 pixels apart aren't found, and lines less than 14 pixels
   apart may be found only in part. With the Spacing typed, they are found down to about 9 pixels. Dots and squares are
   found at 7 pixels without it.

3. **Candidates.** With $H$ the Hessian of $g$, computed with central differences, a checkerboard corner is a local
   maximum of $-\sigma^4 \det H$ where it is positive (a saddle). A dot, or the crossing of two thin lines, is a local
   maximum of $\sigma^4 \det H$ where $\det H$ is positive, with $`\mathrm{tr}\, H`$ positive for a dark mark and
   negative for a light one. A local maximum is taken over a square of half-side $\max(\sigma, S/2)$. It is kept if it
   is above $`0.4 \cdot 0.04^{\,s}`$ times the 95th percentile of all the local maxima, for a Sensitivity $s$: 0.08
   times at the default. The position is where the gradient of $g$ vanishes, by Newton's method from there, at most
   $2\sigma$ away.
4. **Marks.** The candidate must look like a mark on a circle around it ([`measureCircle`](LensChart.cpp#L558-L585)).
   Around a corner, the image crosses the middle of its range exactly four times, and around a crossing there are
   exactly four lines. In both cases, they are at least 30° apart, and opposite ones continue each other within 20°.
   Around a dot, there is only background. This gives the directions of the edges or lines that leave the mark, and
   removes most of the false candidates.
5. **Links.** Two marks are neighbors if the image shows it ([`linked`](LensChart.cpp#L701-L765)). For a checkerboard or
   lines, an edge or a line leaves each of them toward the other, within 15°, and is there at five places between them.
   An edge must also have its bright side on the same side, which it changes at each corner, so that a corner isn't
   linked to the second next one. Between two dots, there is background as light or as dark as around them.
6. **Grid.** From a mark with two linked neighbors on opposite sides, in two directions more than 25° apart, the grid
   grows a step at a time ([`grow`](LensChart.cpp#L850-L902)). Each step is predicted from the steps of the neighbors,
   and the next mark must be linked and within a quarter of the step from there. So the grid follows the curvature and
   the perspective. Then only complete cells are kept: four linked marks, with opposite sides of about the same length
   (25 %) and direction (20°). The largest set of cells that share sides is the chart.
   A mark that one grid has reached doesn't start another, so the time stays in proportion to the number of marks, even
   on irregular dots that make no grid.
7. **Final positions.** Each point is found again in the image that isn't reduced, where the gradient of a
   Gaussian-smoothed image vanishes, with the best $\sigma$ for the distance $S$ to its nearest neighbor in the grid:
   $0.1 S$ between 1.5 and 3 for a checkerboard, $0.175 S$ for dots and $0.1 S$ for lines, at least 1. A point that is
   off by more than 4 % of a step from where a quadratic function of its neighbors puts it is removed
   ([`removeStrays`](LensChart.cpp#L1151-L1205)): something in front of the chart may look like a mark near the right
   place. A chart has at least 12 points, over 3 rows and 3 columns.
8. **Lines.** The rows and the columns with at least 4 points are lines. So are the diagonals, up to 8 in each of the
   two directions, spread evenly among those with at least half the points of the longest one.

The prototype of this method linked marks by their distances alone. On photographs of a board held by hand, it found 130
to 180 points for 54 inner corners, and the false ones spoiled the solution. Steps 4 and 5 look at the image instead,
and remove them all. The strays of step 7 are for a chart that is partly hidden.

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

`functional_lensdistortion_chart` draws charts in HD, distorts them, and detects them. Unless stated, the points are 80
pixels apart, K1 = -0.12 and K2 = 0.02, and the noise is 0.01 for a contrast of 0.8. *Found* counts the true points that
are well inside the image, and the map error is that of the default model solved on the lines (section 10.1).

| Image | Checkerboard: found, median error, map error | Dots | Lines |
|---|---|---|---|
| Plain | 375 of 375, 0.024 px, 0.004 px | 325 of 325, 0.055 px, 0.018 px | 375 of 375, 0.029 px, 0.010 px |
| Blurred by 2 px, noise of 0.05 | 375 of 375, 0.072 px, 0.018 px | 325 of 325, 0.065 px, 0.019 px | 375 of 375, 0.097 px, 0.019 px |
| Tilted, lens off center | 345 of 345, 0.017 px, 0.003 px | 315 of 315, 0.093 px, 0.020 px | 345 of 345, 0.030 px, 0.011 px |
| Strong barrel | 555 of 571, 0.016 px, 0.009 px | 511 of 523, 0.099 px, 0.064 px | 555 of 571, 0.037 px, 0.038 px |
| Partly covered | 311 of 323, 0.022 px, 0.010 px | 262 of 273, 0.055 px, 0.016 px | 268 of 274, 0.029 px, 0.036 px |
| Points 20 px apart | 1445 of 1445, 0.034 px, 0.013 px | 1445 of 1445, 0.016 px, 0.005 px | 1445 of 1445, 0.096 px, 0.011 px |

On about 300 random scenes of each type (size, tilt, rotation, lens, blur, noise, things in front), which were not used
to set the constants, no point got a wrong place in the chart. The median share of the points found was 99 % for
checkerboards, 98 % for dots and 96 % for lines. Lines are the hardest: a tenth of the scenes gave less than 27 % of the
points. A mark was more than 2 pixels off in 9 scenes of dots and 9 of lines.

On photographs, all the 54 corners were found, and nothing else, in 26 images of 640 by 480 pixels of a board held by
hand (the OpenCV samples). On 15 photographs of charts of dots, 13 gave all their 49 points. Only one photograph was
tried for lines. None of the 111 photographs without a chart gave one, for any type.

A chart that covers a quarter of the image says little about its corners. With the lines of four of these photographs
(`left01.jpg`, `left02.jpg`, `left03.jpg` and `left12.jpg`), the error of Solve is 0.07 pixel, but the correction
differs from the calibration that OpenCV publishes for this camera, whose distortion reaches 57 pixels: by 0.06 pixel
RMS up to 0.6 half-width from the center, 0.8 pixel up to 1 half-width, and 2 pixels in the corners. So the hint of
Chart asks to fill the image with the chart, and Result says when the chart covers less than a quarter of it.

Bars on the sides of the image, or a border, change neither the share of the points found nor their errors. Kept in the
image, they would move dots and crossings by up to several pixels, and light dots near them would get a wrong place.

Detecting takes 0.04 to 0.3 second for an HD image and 0.2 to 1.2 seconds in 4K, on one core. Lines and noise take the
most. Small irregular dots, as on gravel, take longer: 2.4 seconds in 4K and 13 in 8K. When a side of the image is plain,
such as the background around a chart, the search for a bar there adds about 0.2 second in HD and 0.8 in 4K, and up to
three times that if it finds some. The detector asks for a cancel several times a second in every step, except that the
search for bars may take one or two seconds between two questions in 8K.

## 8. Snapping points to edges

A click is good to about a pixel, and an edge can be located to about a tenth. The button Snap to Edge (`analysisSnap`)
moves points onto the edges, for the lines with a selected point, or for all the lines of the current frame if nothing is
selected. It is a button because the image can't be read from the overlay (section 6.3), and because a moved point isn't
always a better one: the user decides, and looks at the result. It is one undo step, and it moves the points of the lines
drawn by hand only. Solve is pressed after it.

The edges are those of Find Lines (section 9.1), detected in the image of the frame. An edge has a bright side, and the two
sides of a thin thing, such as a cable, are two edges that have it on opposite sides. If each point went to the edge that
is nearest to it, a line clicked along the middle of a cable would become a zigzag. So
[`snapLine`](LensFindLines.cpp#L628-L671) chooses one side for the whole line:

1. The direction $t$ of the line at a point $d$ is that from the point before to the point after, or to the only
   neighbour at an end. The normal is $\nu$, perpendicular to $t$ in the original image, in pixels.
2. For each of the two sides, the place of $d$ is the nearest one where an edge with that bright side crosses the normal,
   up to 5 pixels from $d$. This place is on the curve that joins the points of the edge, not only on one of them. The
   point only moves across its line. An edge that crosses the normal at less than 45° doesn't follow the line, and is
   ignored.
3. The side is the one with the smaller sum of the distances from the points to their places, where a point without a
   place counts for 5 pixels. The points go to their places on that side, and those without one stay. Along a bar, a few
   points may be too far from that side, and all of them near the other one. So if the roughness of step 4 is over 0.4
   pixel with the nearer side, and the other one has places and is smooth, the line goes to the other one.
4. An edge along the line makes its points smoother, and the edges of other things do the opposite. So for a line of 4
   points or more, the roughness $\rho$ is the RMS distance of the points to the best parabola over the chord of the
   line, before and after the moves. If $\rho$ is larger after, and over 0.4 pixel, the whole line stays as it was. A
   parabola goes through any 3 points, so a line of 3 points is always moved.

All the moves are computed from the positions before the button, so that they don't depend on the order. Two lines that
share a point each move their own, which may separate them.

Result says "Moved 18 of 21 points to an edge.", then "1 line stays as it was: the edges near it don't follow it." if
step 4 left one, and "Lines changed since the last solve." if there was one.

| Case | Error |
|---|---|
| No point of the lines has an edge | "no clear edge near the points. Try a higher Sensitivity, or move them by hand." |
| Edges, but step 4 left all the lines that have some | "the edges near the points don't follow the lines. Move the points by hand." |
| No line drawn by hand on the frame | "no line drawn by hand on this frame." |
| Only detected lines are selected | "the selected lines come from the image already. Select lines drawn by hand, or nothing." |
| No source or no image, lines that can't be read, a host without images in a button press | As for Detect |

Nothing changes then, nor after a cancel.

**What it brings.** On four photographs of buildings (1280 to 1920 pixels wide), the 12 longest lines of Find Lines,
with 7 points each, give a reference. The points are then moved at random, as clicks are, and the table gives the map
error (section 10.1) against that reference, in pixels, on average over 100 draws:

| Error of a click, along each axis | Before | After | Lines left as they were | Points on another edge, with the nearer side and without step 4 |
|---|---|---|---|---|
| 0.5 px | 1.1 to 2.0 | 0.1 to 0.3 | 0 to 3 % | none |
| 1 px | 2.0 to 2.8 | 0.3 to 0.7 | 0.3 to 5 % | 0.2 to 1.4 % |
| 2 px | 3.9 to 7.2 | 1.7 to 3.6 | 5 to 18 % | 5 to 13 % |

The reference comes from the same edges, which have one side each, so this is the best case. With a click error of 2
pixels, a tenth of the points find another edge than the one that was clicked, so zooming in to click still matters. Up
to 3 pixels instead of 5, clicks that are 2 pixels off gain much less (3.6 to 4.8), and up to 8 pixels brings little more
(0.9 to 3.2).

A line along the middle of a drawn bar, clicked with an error of 1 pixel, shows what one side for the line brings. The
numbers are the RMS distance of its 7 points to a parabola, over 400 draws:

| Width of the bar | Before | After | Lines left as they were |
|---|---|---|---|
| 2 to 5 px | 0.74 | 0.02 at most | none |
| 6, 7 px | 0.74 | 0.17, 0.34 | 2, 12 % |
| 8, 10 px | 0.74 | 0.59, 0.73 | 50, 98 % |

Each side of a wider bar is too far from some of the points, and step 4 then leaves the line.

**What step 4 leaves, and what it can't see.** On [the tutorial's](LensDistortion-tutorial.md) plate, the points are corners
of separate windows, and the nearest edge is often that of a brick or of the other side of a frame. Three of its six lines
would become less smooth and stay, 11 of the 37 points move, and the map error goes from 0.63 to 0.70 pixel. Without step
4, it would be 2.4 pixels.

- It sometimes leaves a line that would have been better. At a click error of 0.5 or 1 pixel, this is at most 2.5 % of the
  lines of the photographs, where the edge itself is a little rough. With a strong lens, a line can be too bent for a
  parabola: for one clean edge across the whole image, none to 0.5 % of the lines stay down to K1 = -0.2, 0.8 % at -0.3 and
  3 % at -0.4. Such a line keeps the accuracy of its clicks.
- It doesn't see a line that is moved as a whole, or smoothly, to the edge of something else. At a click error of 1 pixel,
  up to 1.6 % of the lines of the photographs are moved farther from the reference than they were, and up to 6 % at 2
  pixels.
- A line of 3 points isn't checked.

**What it can't do.** It needs an edge along the line, with its bright side on the same side all along. The side of a row
of squares of a checkerboard changes at each square: only about half of the points move, and on a drawn checkerboard
clicked with an error of 1 pixel, the RMS error of the points goes from 1.0 to 0.7 pixel only. Detect is the button for a
chart.

A point that has no edge keeps its error, which can then pull the solution more than before, since the other points
agree. So look at the count in Result, and move or delete the points that stayed.

## 9. Finding the lines

Code: [`LensFindLines.cpp`](LensFindLines.cpp), [`EdgeDetector.cpp`](EdgeDetector.cpp) and [`ImageBars.cpp`](ImageBars.cpp).

The button Find Lines makes the method automatic on a shot with buildings or rooms, after [[1]](#ref-1). It reads the
frames chosen by Frames and N (section 7.1), detects their edges once in the original images, then alternates between
cutting the edges into straight segments and solving.

### 9.1 The edges

[The edge detector of LensDistortion's analysis](EdgeDetector.md) describes the detector, which was written from a
specification of the published method [[8]](#ref-8), without its program ([its sources](EdgeDetector.md#10-sources)). It
takes the luminance of section 7.2, step 1, and gives curves of points that are about a pixel apart and placed to better
than 0.1 pixel on a clean edge.

The image is smoothed by a Gaussian of 1 pixel. An edge is kept from where its gradient is above a low threshold, if it
reaches a high one somewhere. They are 0.015 and 0.05 at the default Sensitivity, for a luminance from 0 to 1, where a
sharp step of height $h$ has a gradient of $0.64\,h$. So a contour must reach a contrast of 8 %, and is followed down to
2.3 %. Both are multiplied by $4^{1 - 2s}$ for a Sensitivity $s$: 4 times more at 0, and 4 times less at 1. They were
chosen on 240 drawn scenes of eight kinds (barrel and pincushion lenses, facades, noise, few lines among many arcs, a
small image), with the default model. The table gives the median map error of each kind, averaged over the kinds
(geometric mean), then the number of scenes above 1 pixel and the number where Find Lines gives up:

| Low, high | Map error | Above 1 px | No result |
|---|---|---|---|
| 0.0075, 0.025 | 0.31 px | 17 | 0 |
| **0.015, 0.05** | 0.31 px | 17 | 0 |
| 0.03, 0.1 | 0.35 px | 19 | 0 |
| 0.06, 0.2 | 0.53 px | 66 | 28 |

**Bars.** A letterbox, a pillarbox or a black border is straight in the distorted image, not in the scene, and its edges
are the longest ones of all. If they stayed, they would say that the lens has no distortion, with a very small error,
and the real lines, which are bent, would be dropped. So the bars are left out of the image before its edges are
detected. [`withoutBars`](ImageBars.cpp#L241-L311) does it, for Detect too, with two rules that are tried on each side
of the image. A side is cut twice at most, by at most 40 % of the image in all. A bar may have two parts, such as a thin
border around a letterbox, and on level stripes, such as siding or blinds, each stripe would pass for the next bar:
there, two stripes at most are lost on a side. After a cut, the other sides are tried again, since an edge of the scene
that meets the side of a bar may have hidden theirs, and a bar may be clean only without the one that it meets in a
corner. The edges are detected three times at most for that, for each of the sensitivities below.

*A clean bar* ([`cleanBarWidth`](ImageBars.cpp#L104-L137)) is made of rows or columns that are each uniform, within 5 % of
the range of the values of the image (1 for Find Lines), and ends by a step of as much, from one row to the next, along
at least a quarter of the side. Two more rows are left out, since an image that was resized with its bars mixes them with
the picture.

*A bar that isn't clean* ([`barWidth`](ImageBars.cpp#L181-L222)), by its noise or the ripples of a compression, is found by
its side. The first edge point that is met from the side of the image is taken at each position along it, and the
line parallel to the side that holds the most of these points is looked for, rather than the nearest one, which may be an
edge of a logo in the bar. There is a bar up to that line if

- the line is straight: at least 70 % of the points that are within 10 pixels of it are within a band of half a pixel,
  which the lens leaves to few lines of the scene;
- these points cover at least 5 % of the larger side of the image;
- the bar is plain, whatever its brightness: the means of squares of 16 pixels are within 0.025 of their median over 90 %
  of its area. The 8 pixels along the line, where a compression leaves ripples, don't count.

The edges are those of the default Sensitivity, since at a higher one the noise of a bar has edges too. At a higher
Sensitivity, fainter bars are looked for after that, on the sides that were cut once at most.

*What isn't a bar.* A plain sky or wall at the side of the image usually stays, since what it meets is bent by the lens, not
level, or too short. But it is cut if it ends at a level and straight edge, such as a roof or the top of a sign near the
middle of a lens with little distortion: nothing in the image tells it from a bar. That edge is lost, with what is in the
plain part. On 360 drawn scenes of signs and roofs, all level and on a plain background, 225 are cut. Three of these get a
map error that is larger by more than 0.5 pixel, 5.8 pixels instead of 0 for the worst, and none loses its result.

On the 240 scenes below with random bars (letterbox, pillarbox, border, one side only, grey or white, noisy, rippled),
one image keeps an edge of its border, which has 2 pixels and strong ripples, where 224 were wrong by more than 1 pixel
when the bars stayed. Without bars, nothing is cut from any of these scenes. On 972 drawn charts with clean bars of 1 to
70 pixels, no point is more than 0.5 pixel off, as without bars. Each rule alone fails on one of the two sets: the first
one misses the noisy bars, and the second one the sides that dots touch.

**Many frames.** An edge whose box has a diagonal shorter than the shortest segment ($L$ of section 9.2) can't give any,
and is dropped as soon as its frame is read. Of the others, the longest are kept, up to 4 million points for all the
frames, which take 64 MB. A frame of 4K full of detail has ten times less.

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

**Stages.** The coefficients of stage 0 of section 5, the first radial one for most models, are solved alone until the
loop settles, then those of the next stage with them, and so on up to all the coefficients. With all of them from the
start, the lines that are not straight in the scene could lead the solution away while they are still there. The
coefficients of the later stages keep their current values until their turn. The first round starts from the current
coefficients or from the defaults: those that leave the edges in the longer segments, measured by the sum of the squares
of their lengths. Coefficients that are far off break every edge, and short segments look straight with almost any
coefficients. If the loop fails from the first ones, it runs again from the others. So from random coefficients, 40
scenes out of 40 give the same error as from the defaults, with the default model and with the fisheye. With Solve
Center off, the center is never solved.

**Cutting.** The points of each edge go to their undistorted positions with the current coefficients. A piece is
accepted as a segment if no point is farther than $T$ from the straight line through its two ends, with the distance of
section 4.1; else it is cut at the farthest point, and its two parts are tried in turn. Consecutive segments that would
be accepted as one are joined. Then 5 points are dropped at each end of a segment, since smoothing rounds the corners,
and a segment shorter than the length $L$ is dropped. A closed edge starts at its farthest point from any of its points,
which is a corner for a polygon. An edge of more than 1000 points is first cut into parts of about 1000, which are
joined again where it is straight: a texture can give very long edges that are cut everywhere, and the time would grow
as the square of their length.

**The first values** of [[1]](#ref-1) are 0.4 pixel and 60 pixels, for images of 640 by 480 pixels. Both must grow with
the image, because the bend of a line does: $`T_0 = 0.4\, M / 640`$ and $`L = 60\, M / 640`$, that is 1.2 and 180 pixels
in HD. If $T_0$ stayed at 0.4 pixel in HD, a horizontal line near the border would be cut into pieces of 160 pixels with
K1 = -0.12, all too short, whereas 1.2 pixels gives pieces of 277 pixels.

**Solving.** The points of a segment are averaged by groups of 20 consecutive ones, at least 3 groups, which makes the
solver much faster and loses nothing. On a busy image, a round solves the 200 longest segments only, and the groups are
larger when they would be more than about 4000 in all. The first round of a stage searches from the current values and
from the defaults, as the button Solve. The next ones only refine its result, so they search from it alone, and from the
defaults if that fails. On the 240 scenes, neither changes the accuracy.

**Time.** In 4K with 300 edges, the loop takes 0.14 to 1 second, depending on the model, and 3 seconds for PanoTools,
whose map has no closed form. This isn't a bound: on three 4K images full of stripes, it takes 5 to 7 seconds for
PanoTools, 2 to 7 for 3DE4 Anamorphic Degree 6 and 0.3 for the default model, and other images may take several times
longer. A cancel is seen within about half a second in 4K all the same, since the solver looks for it each time it tries other
coefficients.

**Tightening.** Before the correction, $T$ must allow for the curvature that the distortion gives to a good line. After
it, only the noise of the edges is left. So after each solve, with the distances $r$ of all the points of the segments
to their fitted lines,

```math
T \leftarrow \min\left( T,\; \max\left( T_{\min},\; \kappa \cdot 1.4826 \cdot \mathrm{median} \lvert r \rvert \right) \right),
\qquad \kappa = 7, \quad T_{\min} = 0.5 \text{ pixel} .
```

The factor 1.4826 makes the median of a Gaussian noise its standard deviation. $\kappa$ is large because a segment is
refused for its worst point: with 1000 points of independent Gaussian noise, at least one is beyond 3 standard
deviations in 93 % of the segments, beyond 4 in 6 %, and beyond 5 in less than 0.1 %. The errors of an edge are not
Gaussian: where another edge comes near, or where the contrast is low, a few points are farther. With $\kappa$ = 5 and
$T_{\min}$ = 0.25 pixel, which the Gaussian noise alone would allow, good lines are cut and the map error is 30 %
larger. $T$ never grows, also from one stage to the next.

**The end.** A stage settles when the RMS of $r$ changes by less than 1 % from one round to the next, when it rises
while $T$ stays the same, or after 20 rounds. In the second case, the longest segments of a busy image keep changing
places, and going on doesn't make the result better: the scenes have the same errors with 8 rounds on average as with
11. The RMS and not the sum of squares is compared, since the number of points changes between rounds.

Each round does two things that a single pass can't. Lines that the distortion had broken into pieces become one long
segment, which says more about the distortion. And curves that had passed as straight under the first tolerance are
dropped.

### 9.3 The result

The 100 longest segments become detected lines. They replace the detected lines of these frames, as in section 7. Each
is reduced to at most 20 points, by averaging as many groups of consecutive points of equal size: this keeps the text
short and the noise low, and the bend within a group is negligible. A last Solve, on all the lines of the node, sets the
coefficients, Solve Error and Result, in the same undo step. Result is that of Solve (section 2), with "Found 33 lines
on 1 frame." after the warnings. Reject then removes the segments that follow real curves.

Progress and cancel are as for Detect, also during the loop. These are the errors besides those of section 7.1, and they
leave all the parameters as they were:

| Case | Error |
|---|---|
| A round has too few segments to solve | Find Lines: not enough straight edges found. Try a higher Sensitivity, or draw lines instead. |
| The model can't straighten the segments without a fold | Find Lines: no valid correction found for the edges of this image. Check that the model fits this lens, or draw lines instead. |
| The segments are solved, but not with the other lines of the node | Find Lines: no valid correction found with the lines already there. Check the lines drawn by hand and those of the other frames. |

### 9.4 What was measured

On the 240 scenes, the median map error is 0.31 pixel, averaged as above, 17 scenes are above 1 pixel, and none is
without a result. The worst kinds are small images of 640 by 480 pixels, whose lines are short (0.54 pixel), and scenes
with few lines among many arcs (0.49 pixel). Without noise and clutter, the error is 0.015 pixel.

Of four photographs of buildings, two with barrel and pincushion distortions of 8.5 and 9.7 pixels, one with a wavy
distortion of 2 pixels, and one with a pincushion distortion of 4.4 pixels, all give lines on the buildings and a
corrected image where they look straight. A panorama, whose straight things are curved by the projection, gives "not
enough straight edges found". There is no ground truth for these.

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

### 10.4 The tests of Detect, Find Lines and Snap to Edge

- **Detect**, without a host (`functional_lensdistortion_chart`): the images of section 7.3 and random scenes. At least
  95 % of the points of the images, no false point, and bounds on the errors just above those of section 7.3. For an
  anamorphic lens and a square-on checkerboard, the map error is 0.012 pixel, and 0.52 pixel without the diagonals. An
  image without a chart gives no line. Bars and a thin border change nothing, a cancel is obeyed at once in every
  step, and the work on irregular dots is bounded.
- **The edge detector** (`functional_lensdistortion_edges`): see [its document](EdgeDetector.md).
- **Find Lines**, without a host (`functional_lensdistortion_findlines`): 12 straight edges and 3 arcs, with K1 = -0.12
  and K2 = 0.02, then drawn scenes. An edge that the first round breaks is one segment in the last, $T$ never grows, no
  arc is left, and the map error goes from 4 pixels after the first round to less than 0.02 pixel. On a drawn scene with
  a noise of 0.5 %, it goes from 5.4 to 0.045 pixel, and with clutter and a noise of 2 %, from 6.4 to 0.13 pixel. With
  bars of several kinds (black, grey, noisy, compressed, on one side, a thin border) around a scene, it ends at 0.02 to 0.07
  pixel, and dark or plain parts of the scene that aren't bars are kept. The test also checks that the corners are
  dropped, the order of the stages, starts that are far off, the result when the undistorted image is scaled, the limits
  on the number of lines and on the time, and the cancel.
- **The buttons**, on a fake host (`overlay_host.cpp`): one undo step, the progress, a cancel that changes nothing, when
  they are enabled, and that they refuse to run under the name of DaVinci Resolve. For Snap to Edge, also which lines move,
  with and without a selection, and a line that would become less smooth. The rules of section 8 are tested without a host,
  with Find Lines: bars of 3 to 8 pixels clicked along their middle, an edge whose bright side changes, and steps.
- **hostDemo** (`functional_lensdistortion_detect`): `hostdemo_detect.py` draws the three charts and a street in linear
  light, and distorts them with LensDistortion itself. In a new instance, Detect then Solve must give that lens back
  within 0.2 pixel, and Find Lines within 2 pixels: they measure 0.07 to 0.10 pixel, and 1.0 to 1.2 pixels. This is the
  largest distance between the two STMaps, which also counts what lines can't see, such as a small change of
  perspective. So it is several times the map error, and the bound of 2 pixels fits this street only. The street is also
  read 12 times darker, and with a letterbox. On 21 lines along this street, clicked with an error of 1 pixel along each
  axis, Snap to Edge then Solve give a largest distance of 0.75 pixel, and Solve alone 9 pixels. The test also reads
  several frames, replaces detected lines and keeps drawn ones, and checks the errors.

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
- **Undo in some builds of Natron.** Each button is one undo step, but a bug of Natron, in the builds without its fix, can
  undo two buttons pressed one after the other together, such as Find Lines and Reject.
- **Edited detected lines are replaced** by the next Detect or Find Lines on their frame, since they are still detected
  lines. Undo brings them back.
- **Find Lines needs long edges.** An edge must be at least as long as a tenth of the image, without a gap. On the
  facade of [the tutorial](LensDistortion-tutorial.md), whose straight things are rows of separate windows, it finds
  nothing, whatever the Sensitivity: a person sees that the windows are aligned, and the edges don't. Lines must then be
  drawn.
- **Find Lines trusts long edges.** A curve that is nearly straight, such as a sagging cable or a cornice in an
  old building, may pass for a line. Its error is often small, so a look at the lines is worth more than Result.
- **Only plain and level bars are left out** (section 9.1). A bar that is tilted, or that carries a logo or a timecode over
  more than a tenth of its length, may stay, as may a very thin border with strong ripples. For Find Lines, its side is then
  a line of the scene, and pulls the solution toward no distortion, with a small error. So do other straight things added
  to the image, such as a frame line or the box of a caption. Their lines must be deleted, or the image cropped first. For
  Detect, such a bar may move the dots and the crossings that it touches.
- **A plain part of the picture may be taken for a bar**, if it ends at a level and straight edge (section 9.1). Find Lines
  then loses that edge, and Detect may lose the outer row of a chart without distortion.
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
