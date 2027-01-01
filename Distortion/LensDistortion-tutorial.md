# LensDistortion: a tutorial on a building in Hamburg

## TL;DR

A lens bends straight lines. To find out by how much, connect a LensDistortion node to the shot,
draw about six lines over things that are straight in the scene, and press **Solve**: the node then
shows the image with these lines straight. Place the graphic or the 3D render over this corrected
image, but don't deliver it. Instead, distort the added element alone with a second LensDistortion
node, with the same coefficients and **Direction** set to **Distort**, and merge it over the image
as it was filmed. The original pixels are then never resampled.

## Summary

This tutorial hangs a long sign on the facade of a building, photographed with a wide-angle zoom.
The rows of windows look straight at first sight, but the lowest one bends by 17 pixels. A sign with
straight edges, put directly on the photograph, can't follow it.

The first part finds the distortion. Six lines are drawn along the windows and the edge of the
building, and Solve finds the coefficients that make them all straight, to half a pixel. A seventh
line, with a misplaced point, then shows what a bad line does, how to see which one it is, and how
to get rid of it.

The second part adds the sign on the corrected image, where the facade is a flat plane, then bends
the sign as the lens would have done. It explains why only the sign is distorted, and not the whole
composite. It ends with the parts of the sign and of the image that go out of the frame, and with
the same result through an STMap.

The last part goes further: lines on several frames, lines that the plug-in finds itself, other
models, anamorphic lenses, how to check a correction, and what lines can't tell. A table of common
mistakes closes the page.

## Introduction

A perfect lens would draw every straight edge of the scene as a straight line. Real lenses move each
point of the image, mostly towards the center or away from it, and the more so the farther it is
from the center. This is *lens distortion*. When straight lines bulge outwards, it is called barrel
distortion, and it is common at the wide end of zooms. When they bend inwards, it is called
pincushion distortion.

A compositor meets it when something that the lens didn't film goes over the shot. A flat graphic
has straight edges, and a 3D renderer has a perfect lens, so neither fits an image that is bent.
Either the shot is corrected, or the added element is bent. In practice, both are needed, one after
the other. The element is placed over the corrected image, because that is where straight things are
straight and where perspective tools such as a corner pin work. The final image, however, is the one
that was filmed, distortion included: this is what the director of photography framed, what the next
shots look like, and what has all its sharpness.

This diagram shows the path of the images. The corrected image is for the work only, and the output
is made of the original image and of the distorted element.

```mermaid
flowchart LR
    P[Plate, as filmed] --> U[LensDistortion: Undistort]
    U -. to place the element .-> E[Added element]
    E --> D[LensDistortion: Distort]
    U -. same coefficients .-> D
    D --> M[Merge over the plate]
    P --> M
    M --> O[Output]
```

The correction isn't needed when nothing straight or tracked in 3D is added: a colour correction,
a small patch that is painted or a soft glow don't show it.

[The project](#the-project) says how to get the Natron project and the photographs. [Removing the
distortion](#removing-the-distortion) finds the coefficients of the lens, and [Adding a
sign](#adding-a-sign) uses them. The topics of [Going further](#going-further) can be read in any
order, and [Common mistakes](#common-mistakes) goes from symptoms to remedies. You need to know how
to build a node graph, use the viewer and merge two images, but nothing about lenses. The steps are
written for Natron 2.6; the parameters are the same in other OpenFX hosts.

## The project

The footage is two photographs of the Sprinkenhof, an office building in Hamburg, taken by [Fred
Romero](#credits) twelve minutes apart, with the same camera and lens, at the same focal length of
18 mm. They stand for two frames of a shot. The first one is the *plate*, the image that the sign
goes on. The second one is used only in [Several frames](#several-frames).

![Two photographs of a large brick building with rows of white windows: on the left a close view of a facade from below, on the right the whole building seen from across the street](doc/lens-tutorial/footage.jpg)

*Frame 1, the plate, and frame 2.*

The Natron project, `lensdistortion-tutorial.ntp`, has a backdrop for the plate and one for each
part of this page. It scales the photographs to 1920 by 1280 pixels, and all the positions below are
in pixels of this size, from the bottom left corner. The project comes in
`lensdistortion-tutorial.zip`, with the script `download-footage.py`, which downloads the
photographs from [Wikimedia Commons](#ref-photo1) (23 MB) and checks them. You need Python 3.8 or
later for it. (The Python of the python.org installer for macOS first needs its `Install
Certificates.command`, in its folder of the Applications folder, run once.)

Make the project with the script
[doc/lens-tutorial/make_project.py](doc/lens-tutorial/make_project.py) and NatronRenderer, Natron's
command-line renderer. This needs a Natron 2.6 whose LensDistortion has an **Analysis** tab, such as
a recent [weekly build](https://github.com/NatronGitHub/Natron/releases/tag/natron-weekly).
NatronRenderer is `Natron.app/Contents/MacOS/NatronRenderer` on macOS, `NatronRenderer` at the top
of the installation folder on Linux, and `bin\NatronRenderer.exe` in it on Windows. Run it in an
empty folder: it writes the project, the zip file and `download-footage.py` there. In the commands
below, replace each `<...>`, brackets included: `<NatronRenderer>` with its full path, and
`<openfx-misc>` with the path of a checkout of openfx-misc.

```bash
"<NatronRenderer>" -t "<openfx-misc>/Distortion/doc/lens-tutorial/make_project.py" </dev/null
python3 download-footage.py
```

In the Windows Command Prompt, write `<nul` instead of `</dev/null`, and `py` instead of `python3`.
If the server doesn't answer, run `download-footage.py` again later: it keeps the files that it has.

Open the project in Natron to look at the finished graphs, or render their results to the `renders`
folder, from the folder of the project:

```bash
"<NatronRenderer>" -w WriteUndistorted -w WriteCheck -w WriteFinal 1 lensdistortion-tutorial.ntp </dev/null
```

To follow the steps instead, start a new project. Read the first photograph, set the project format
to 1920 by 1280, and connect a Reformat node to the Read node to scale the photograph to that size.
The node `Plate` of the tutorial's project does this.

## Removing the distortion

Look at the lowest row of windows. In the photograph, the bottom left corners of the frames seem to
be aligned. Put a straight line from the first one to the last one, and the middle windows come 17
pixels below it.

![Two strips of the facade, with a dotted straight line from the first window to the last: in the upper one the windows in the middle pass below the line, in the lower one they all touch it](doc/lens-tutorial/bow.jpg)

*The lowest row of windows and a straight line. Top: as filmed. Bottom: corrected.*

This bend is all that LensDistortion needs. It doesn't have to know what the building is, how large
it is or where the camera stood, only which points of the image are on a straight line in the scene.

### Draw the lines

Create a LensDistortion node (in the Transform group), connect its Source input to the plate, and
view it. Leave **Direction** at **Undistort**, its default. As long as the coefficients are 0, the
image doesn't change. Open the **Analysis** tab of the settings panel. **Show Lines**, **Solve**
and **Tool** are also above the viewer.

1. **Set Tool to Add Line.**
2. **Click along something straight**, from one end to the other: here, the bottom left corners of
   the window frames in the lowest row. A thin segment joins the last point to the pointer. Zoom in
   for each click, and press the button, drag, then release it to adjust the position.
   **Backspace** takes the last point back.
3. **Press Enter to end the line.** The next click starts another one.
4. **Draw the other lines** in the same way. This table has the six lines of the project.

   | Line | Follows | Positions |
   |---|---|---|
   | 1 | Lowest row of windows | (38, 213), (143, 216), (375, 220), (653, 227), (993, 239), (1398, 263), (1864, 295) |
   | 2 | A row in the middle | (48, 579), (217, 606), (410, 639), (762, 699), (1204, 770), (1728, 853) |
   | 3 | A row near the top | (194, 950), (335, 991), (495, 1039), (672, 1090), (872, 1145), (1093, 1202), (1333, 1260) |
   | 4 | A column of windows on the left | (412, 1015), (355, 897), (290, 762), (217, 606), (134, 425), (38, 213) |
   | 5 | A column of windows on the right | (1633, 1198), (1676, 1043), (1728, 853), (1790, 607), (1864, 295) |
   | 6 | The edge of the building, against the sky | (218, 1041), (170, 963), (127, 890), (77, 810), (31, 733), (3, 682) |

![The plate with six white lines with square points: three along rows of windows, two along columns of windows, and one along the left edge of the building](doc/lens-tutorial/lines.jpg)

*The six lines, before Solve.*

Do zoom in. We also clicked these six lines with the whole image in the viewer, at a quarter of its
size, where a click can't be more precise than about 2 pixels. Solve then finds a correction that is
off by up to 19 pixels near the borders, instead of 2 or 3.

To change a line, set **Tool** to **Select** and drag a point, or drag a segment to move the whole
line. **Add Point** inserts a point where you click on a segment, and **Remove Point** deletes one.
**Delete** deletes what is selected.

Good lines matter more than many lines:

- **Near the edges of the image.** The distortion is largest there. A line through the center stays
  straight whatever the lens, and says nothing.
- **Long.** The bend of a line grows with the square of its length, but the error of a click doesn't
  grow.
- **In several directions, and on all the sides of the image.** The correction is only a guess where
  there is no line.
- **On something really straight.** Window frames, walls, kerbs and door posts are good. A roof can
  sag, a hanging cable always does, and an old wall may lean and bend.
- **Always on the same feature.** Along a row of windows, click the same corner of each frame. All
  the points must be on one line of the scene, and not simply close to it.

Two points always make a straight line, so a line needs at least three points, and those in excess
of two are what counts. Five to seven points on each line are a good number.

### Solve, and read the error

Press **Solve**. The image is corrected, and the lines, now green, follow it: each point is drawn on
what it was clicked on. **Result**, at the bottom of the tab, says "6 lines on 1 frame, error 0.46
px.", then gives the largest error and its line, by the positions of its ends. The Controls tab has
the coefficients: **K1** is -0.0775, **K2** is 0.0256, and **Center** is (-0.006, 0.008), which puts
the center of the distortion 5 pixels left of the center of the image and 8 pixels above it. The
negative K1 is that of a barrel distortion.

**Solve Error** is the distance of the points to a straight line, in pixels of the photograph, as a
root mean square over all the points. Before the correction, the lowest row alone had an error of
6.3 pixels. What remains, half a pixel, is about what a careful click can do, so there is nothing
more to gain. To see the error of a single line, put the pointer over it: it is written next to the
line. Here, all six are between 0.26 and 0.75 pixel.

![Natron's viewer with the corrected photograph and the six green lines; "0.3 px" is written next to the lowest line, and the controls Tool, Show Lines and Solve are above the image](doc/lens-tutorial/viewer.jpg)

*The viewer after Solve, with the pointer over the lowest line.*

The image is corrected, so a few points are now outside the frame: what they follow has moved out of
it. A small error says that the lines are straight. It doesn't say that the correction is right
everywhere, and [Checking the result](#checking-the-result) explains how to know.

### Find a bad line, and solve again

Sooner or later, a point is misplaced, or a line follows something that isn't straight. To see what
happens, draw a seventh line along the row of windows just above the lowest one. Click the bottom
left corner of seven frames, but for the last one, click on the metal bracket below the window, near
(1808, 549) in the corrected image. (The node `LensSlipped` of the project has this line.)

The line is red as soon as it is drawn, because its error, 15 pixels, is above **Threshold**, which
is 10 pixels. Now press **Solve** all the same. The result is much worse: Solve Error goes from 0.46
to 5.5 pixels, and the errors of the good lines rise too, up to 4.7 pixels. Solve looks for the best
compromise between all the lines, so one bad line spoils the correction for all of them: it even
puts the center of the distortion about 380 pixels too far to the right. **Result** begins with two
warnings, "1 line is off by more than 10 px." and "Uncertain value: Center x." At its end, it says
that the largest error is 12.36 pixels, and gives the ends of that line.

![Two views of the facade with the lines over it: on the left, six green lines and a red one whose last segment turns down, on the right, the six green lines alone on the corrected image](doc/lens-tutorial/solve.jpg)

*Left: after Solve with the bad line. Right: after Reject and a second Solve.*

Press **Reject**: it deletes the lines whose error is above Threshold, here the red one. Then press
**Solve** again. The error is back to 0.46 pixel, with the same coefficients as before. Reject only
deletes lines, so don't forget the second Solve. If it deletes a line that you wanted to keep, undo
it.

Reject isn't the only way, and often not the best one. This line has only one wrong point: move it
to the corner of the window with the **Select** tool, solve, and there are seven good lines, with an
error of about 0.5 pixel.

Don't rely on the colours alone, because the default Threshold is large. If one click in the middle
of a row is 10 pixels off, the line has an error of 3 pixels only, and is green, but the correction
is wrong by 10 to 16 pixels at some places of the image. So look at the errors as well. When Solve
Error is above one pixel, look in Result for the line with the largest error, correct it, even if it
is green, and solve again. Take care if you lower Threshold: a bad line raises the errors
of the good ones too, and Reject deletes all the lines above the threshold at once.

## Adding a sign

The sign is a flat orange banner of 1900 by 108 pixels, made with a Text node. It goes on the brick
between the lowest windows and the arcade, over the full width of the image.

### Place it on the corrected image

Connect a CornerPin node to the Text node, and merge it over the LensDistortion node that corrects
the plate, as `MergeCheck` does in the project. Set the points of CornerPin so that the corners of
the sign are at these positions, from the bottom left corner and counterclockwise: (-24, 102),
(1877, 135), (1852, 240) and (9, 170). The edges of the sign are now parallel to the row of windows
over their whole length, because a corner pin is a change of perspective, which keeps straight lines
straight, and the corrected facade is straight too.

![Two views of the facade with an orange sign that says OPEN DAY 4 AUGUST: on the left on the corrected image, on the right on the original photograph](doc/lens-tutorial/sign.jpg)

*Left: the sign on the corrected image, for the work. Right: the final image.*

The same corner pin directly on the photograph doesn't work. The four corners can be put in the
right place, but the edges between them stay straight, while the facade bends. Halfway along, the
sign is then about 17 pixels too high, which is a fifth of its height there.

![Two close-ups of the middle of the sign, under the lowest windows: on the left it almost touches the window sills, on the right it hangs lower, as it should](doc/lens-tutorial/pinned.jpg)

*The middle of the sign. Left: pinned directly on the photograph. Right: pinned on the corrected
image, then distorted.*

### Put the distortion back on the sign

1. **Copy the LensDistortion node** and connect the copy to the CornerPin node, so that its Source
   input is the sign alone.
2. **Set Direction to Distort** in the copy. The sign now bends as the lens would have bent it.
3. **Link the coefficients** K1, K2 and Center of the copy to those of the first node, as [Natron's
   guide](#ref-link) explains, so that a new Solve changes both.
4. **Merge the copy over the plate**, as it was filmed, with a Merge node. This is the final image.

The first LensDistortion node isn't in the path of the final image any more. It was used to find the
coefficients and to place the sign.

### Don't distort the whole composite

It is tempting to do the opposite: to put the Distort node after the Merge node of the corrected
image, so that everything is corrected and then bent back. The geometry is right, but the plate is
damaged, in two ways.

![Four close-ups: at the top, a window and bricks, sharp on the left and slightly blurred on the right; at the bottom, the lower left corner of the image, complete on the left and with black borders on the right](doc/lens-tutorial/twice.jpg)

*Left: only the sign is distorted. Right: the whole composite is corrected, then distorted back.*

- **It is softer.** Each of the two nodes computes new pixels between the old ones. In this
  photograph, the finest details lose about 30 % of their contrast. With the sign alone distorted,
  the pixels of the plate that the sign doesn't cover are exactly those of the photograph.
- **Its borders are lost.** The corrected image is larger than the frame, as the next section
  explains, and what was cropped can't come back. This leaves black borders, 45 pixels wide on the
  left and the right.

If the plate itself must be changed while it is corrected, to paint out a window for instance,
extract the changed area with a mask, distort this patch and its mask, and merge them over the
original image, as for the sign.

### Format and overscan

To straighten a barrel distortion, the image is stretched outwards. Its corners move by about 72
pixels, and the corrected image goes from -60 to 1980 horizontally and from -40 to 1319 vertically,
while the frame is still 1920 by 1280. The part outside the frame is called *overscan*. This matters
in three places.

- **The corrected image.** By default, **Crop To Format** cuts it at the frame, which is fine to
  place an element in the viewer. Uncheck it to keep the whole image, if the borders are needed
  downstream.
- **The added element.** Anything that is to reach the border of the final image must go beyond the
  frame on the corrected one. This is why the left corner of the sign is at -24: once distorted, it
  comes back inside the image. For the same reason, a 3D render must be made with overscan, here at
  least 60 pixels on the left and the right and 40 at the top and the bottom. Otherwise the
  distorted render stops before the border of the plate.
- **The unit of the coefficients.** K1, K2 and Center are relative to half the largest dimension of
  the *format*, here 960 pixels. With **Format** at **Default**, this is the format of the image in
  the Source input. A 3D render with overscan may have a larger format than the plate, and the same
  coefficients then give another distortion. For example, if the render is 2112 by 1408 pixels, with
  96 pixels more on the left and the right and 64 more at the top and the bottom, it is off by up to
  6 pixels. To get it right, give the area of the plate to the Distort node. Set **Format** to
  **Size**, **Bottom Left** to (96, 64) and **Size** to (1920, 1280), then move the result by (-96,
  -64) with a Position node to merge it. Or put the Position node before the Distort node, and set
  **Format** to **Project**, if the project has the format of the plate. An OpenEXR render whose
  display window is that of the plate, with the overscan only in its data window, has no such problem.

### The same with an STMap

An *STMap*, or UV map, is an image whose red and green channels hold a position for each pixel: the
place in the source where this pixel comes from. LensDistortion can write its distortion as such a
map, which other applications can apply without knowing the model of the lens.

1. In a copy of the first node, still connected to the plate, set **Direction** to **Distort** and
   **Output Mode** to **STMap**.
2. Connect the sign, after its CornerPin node, to the Source input of an STMap node, and the map to
   its UV input.
3. Merge the result over the plate.

The project has these nodes (`LensSTMap`, `ApplySTMap` and `MergeSTMap`), and the image is the same
as before, except for about 200 pixels at the left end of the sign. An STMap node set to its
defaults keeps the positions of the map inside the frame, so the overscan of the sign is lost. When
both ways are possible, prefer the Distort node.

Write a map to a file with floating-point pixels, such as an OpenEXR file: 8 bits are too few for
positions. [Another page](#ref-distortion) explains how STMap reads a map.

## Going further

### Several frames

One frame doesn't always have enough straight things, or has them on one side only. As long as the
lens doesn't change, lines can be drawn on any frame of the shot: move to another frame, and draw.
The viewer shows only the lines of the current frame, but Solve uses all of them, and finds a single
set of coefficients.

In the project, `LensTwoFrames` has the six lines of frame 1 and four lines on frame 2.

![The whole building with four white lines: along the edge of the roof, along a low row of windows, and along two columns of windows](doc/lens-tutorial/second.jpg)

*The lines of frame 2.*

Result says "10 lines on 2 frames, error 0.51 px." The coefficients, K1 = -0.0745 and K2 =
0.0234, are close to those of the first frame. The four lines of frame 2 alone would also be
straight, with the same error of 0.51 pixel, but the correction would be off by up to 11 pixels
where there is no line, on the right of the image. Result warns about it, and begins with "Uncertain
value: Center x." This means that other values of Center would make these lines as straight. When
you read this message, draw more lines where there are none, on this frame or on another one, or
uncheck **Solve Center**, which leaves Center as it is.

A zoom changes the distortion, and often a change of focus too. The coefficients that Solve finds
are not animated, so a shot with a zoom needs one node for each focal length, and the coefficients
in between have to be keyed by hand.

### Lines without drawing

Two buttons of the Analysis tab find lines in the image by themselves.

**Find Lines** looks for the straight edges of an ordinary shot, makes lines of the longest ones,
and solves. It needs edges that are longer than about a tenth of the image, without a gap: cornices,
kerbs, door frames, the edges of a room. It finds nothing on our plate, whatever the
**Sensitivity**, because its straight things are rows of separate windows: you see that they are
aligned, but no edge goes from one window to the next. When it finds lines, look at them as if you
had drawn them, delete those that follow something curved, and press **Solve**.

**Detect** is for a chart, if one can be filmed with the same lens, at the same focal length and
focus. It is the most accurate way. Choose a checkerboard, dots or lines in **Chart**, and let the
chart fill the frame up to its edges, in one frame or over several: with **Frames** set to **Every N
Frames**, Detect reads them from the current frame to the end of the clip. Then press **Solve**.

The lines drawn by hand are kept, and count in the solution with the others.

A third button, **Snap to Edge**, doesn't make lines, but moves the points that you have clicked to
the nearest edge, across their line and by 5 pixels at most. It is for lines along a real edge, such
as the side of a wall or a door frame: draw them, press **Snap to Edge**, then **Solve**. To move
only some lines, select a point of each first. It brings nothing to lines like ours, which join the
corners of separate windows: the nearest edge is often that of a brick or of the other side of the
frame. It leaves the lines that would get less smooth, here three of the six, and **Result** says
so. It moves 11 of the 37 points, Solve Error goes from 0.46 to 0.40 pixel, and the correction
isn't better. Undo takes the points back.

### Choosing a model

The *model* is the formula that says how the lens moves the points. The first **Model** of the list,
the default one, has two coefficients and a center, and it is enough for most spherical lenses.
Solve handles the others too, which is useful when another application, such as a 3D tracker, needs
the coefficients of its own model. Three things to know:

- The models with more coefficients need more lines, in more directions. 3DE Classic and the 3DE4
  anamorphic models need oblique lines. Result names the uncertain values.
- The field of view, the focal length, the filmback and the pixel aspect of the 3DE models describe
  the camera. Solve uses them and doesn't find them: set them first.
- If the other application has already found the coefficients, choose its model, copy the values, and
  don't solve.

If the error stays at several pixels on all the lines, and no line is much worse than the others,
then the lines are probably good and the model doesn't fit the lens. This happens with a fisheye
lens solved with the default model, and with an anamorphic lens solved as a spherical one.

### Anamorphic lenses

An anamorphic lens squeezes the image, and bends horizontal and vertical lines differently. Set
**Lens** to **Anamorphic** in the Controls tab. Solve then also finds **Asymmetric**, the difference
between the two directions. [Another page](#ref-analysis) explains how it does. Three things change.

- **Set Squeeze first**, and Twist if the lens is rotated on the camera. Solve doesn't find them,
  but uses their values.
- **Draw at least two oblique lines**, far from horizontal and vertical, on top of the others.
  Horizontal and vertical lines alone can't tell K1 from Asymmetric: many combinations straighten
  them all. The ramp of a staircase, a gable, or a facade that is seen at an angle will do.
- **Draw more lines.** There are six coefficients to find instead of four.

### Checking the result

Solve Error only knows the lines that it was given. Three checks tell more.

**Look at something that has no line.** Choose a row of windows, a kerb or a door that you didn't
use, and compare it with a straight line. In LensDistortion itself, draw a line there and don't
press Solve: it takes the colour and the error that the current coefficients give. Here, the four
lines of frame 2 have errors of 0.3 to 0.8 pixel with the coefficients found on frame 1 alone,
against 0.9 to 3.6 pixels without correction. The coefficients are therefore good for both.

**Solve again with other lines.** If a line is taken away and the coefficients barely change the
image, the lines are enough. In our example, any five of the six lines give nearly the same
correction as the six. Compare the images and not the numbers: K1, K2 and Center partly make up for
each other, and quite different values can give the same image.

**Look at the borders** of the image, where the correction is largest and where it goes wrong first.

What accuracy can you hope for? We drew 96 lines along the windows of both photographs, found
the coefficients from all of them, and took the result as a reference. Once a change of perspective
is taken out, the correction from the six lines differs from it by 0.6 pixel (root mean square over
the image), and by 2.5 pixels at worst, near a corner. It differs by 1 pixel from the calibration
that the [Lensfun database](#ref-lensfun) has for this type of lens at 18 mm. With clicks that
are off by 1 pixel at random, instead of the half pixel of careful ones, expect 1.3 pixels.

### What lines can't tell

The method asks a single question: is it straight? So it can't measure anything that keeps straight
lines straight.

- **The size and the position of the image.** A corrected image could be larger, shifted or
  turned, and its lines would be as straight. The model makes a choice: it leaves the center of the
  distortion in place, and doesn't change the scale there.
- **The perspective.** The six lines are straight in the corrected image, but the rows and the
  columns of windows still converge, because the camera was looking up. To see the facade from the
  front, use a corner pin after the correction.
- **The squeeze of an anamorphic lens**, as explained above.
- **The focal length**, and the position of the camera. A 3D tracker finds them, preferably on the
  corrected image.

### Known limits

- The coefficients that it finds are not animated: a lens that changes during the shot isn't
  supported.
- It doesn't correct colour fringes at the edges of the image, or dark corners, which are other
  defects of lenses.
- It corrects what the lens did at the distance and the focal length of the shot. Coefficients found
  on another shot are only as good as the settings are the same.

## Common mistakes

| Symptom | Cause and remedy |
|---|---|
| **Solve** is disabled | There are too few points: draw at least two lines, with three points or more, and enough points in all. The more coefficients **Model** has, the more it needs. |
| Nothing happens when you click in the viewer | **Show Lines** is off, or **Tool** isn't **Add Line**. |
| A click adds a point to the previous line | It wasn't ended. Take the point back with Backspace, and press Enter. |
| A line follows a wall and is red | A point is misplaced, or the wall isn't straight. Move the point, or delete the line, and solve again. |
| All the lines are green, but Solve Error is several pixels | A line is bad, but stays below **Threshold**. Result names the one with the largest error. |
| "No valid correction found" | A point is far away from its line, often on another row. Result names the least straight line. |
| Result begins with "Uncertain value: Center x." | The lines are on one side of the image. Add some on the other side, or uncheck **Solve Center**. |
| The image is corrected where the lines are, and wrong elsewhere | There are no lines there. Add some, on another frame if needed. |
| The sign is bent the wrong way | **Direction** is still **Undistort** in the second node. |
| The added element fits in the middle and not near the borders | Its format isn't that of the plate. Set **Format** in the Distort node, as in [Format and overscan](#format-and-overscan). |
| The added element stops before the border | It has no overscan. Make it larger than the frame. |
| The final image is soft, or has black borders | The whole composite was distorted back. Distort only the added element. |

## Credits

All the images of this page are made from two photographs by Fred Romero, *Hamburg - Sprinkenhof
(7)* and *Hamburg - Sprinkenhof*, taken on 4 August 2016 and published under the [Creative Commons
Attribution 2.0 licence](#ref-licence): the [first one](#ref-photo1) and the [second
one](#ref-photo2). They were scaled, cropped and corrected for distortion, and lines and an
imaginary sign were drawn over them. The photographer doesn't endorse this page or these changes.

## References

- <a id="ref-photo1"></a>Fred Romero, *Hamburg - Sprinkenhof (7)*, 2016, on [Wikimedia
  Commons](<https://commons.wikimedia.org/wiki/File:Hamburg_-_Sprinkenhof_(7).jpg>).
- <a id="ref-photo2"></a>Fred Romero, *Hamburg - Sprinkenhof*, 2016, on [Wikimedia
  Commons](https://commons.wikimedia.org/wiki/File:Hamburg_-_Sprinkenhof.jpg).
- <a id="ref-licence"></a>The Creative Commons Attribution 2.0 licence:
  [creativecommons.org/licenses/by/2.0](https://creativecommons.org/licenses/by/2.0/).
- <a id="ref-lensfun"></a>The Lensfun database of lenses:
  [lensfun.github.io](https://lensfun.github.io/). The entry used here is in
  [slr-canon.xml](https://github.com/lensfun/lensfun/blob/master/data/db/slr-canon.xml).
- <a id="ref-link"></a>Natron's guide, [Linking
  parameters](https://natron.readthedocs.io/en/rb-2.6/guide/getstarted-environment-anim.html#linking-parameters).
- <a id="ref-distortion"></a>[LensDistortion, IDistort and STMap: warping an image through a
  map](Distortion.md).
- <a id="ref-analysis"></a>[LensDistortion's lens analysis: specification](LensAnalysis.md): how
  Solve works, and its accuracy.
