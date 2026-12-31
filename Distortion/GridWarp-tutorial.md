# GridWarp: a tutorial on Big Buck Bunny

## TL;DR

GridWarp bends an image with two grids: what lies under a point of the **source grid** moves to the
same point of the **destination grid**. Draw both grids over the part to change, put their lines on
its features while both grids are visible and move together, then hide the source grid and drag the
points of the destination grid. For a moving subject, key both grids where its motion changes. For a
morph, fit the source grid to the first subject and the destination grid to the second one, set
**Output** to **Morph**, and key **Warp** and **Mix** from 0 to 1.

## Summary

This tutorial makes three effects with GridWarp, on three short pieces of the open film *Big Buck
Bunny*. The first one is a still warp: it widens the smile of a rabbit on one frame. The grids are
drawn over its muzzle only, their points are placed on the mouth, the nose and the cheeks, and two
points of the destination grid then lift the corners of the mouth.

The second effect makes this warp follow the head, which turns and moves for one second. Both grids
are moved together on six key frames, and Natron interpolates them in between. The third effect is a
morph from the rabbit to a squirrel in another shot: one grid is fitted to each head, and follows
it, and the two images are bent towards each other while they dissolve. The two faces then share
their eyes, nose and mouth on every frame.

The advanced topics then cover keys, folds, tracks, masks, backgrounds, and the reuse of a warp on
another image. A table of common mistakes closes the page.

## Introduction

*Warping* an image means moving its parts without cutting it: a smile gets wider, a wall gets
straight. A *morph* warps two images at once, so that their subjects have the same shape at each
moment, and dissolves from one to the other. Both need a way to say where each part goes. In
GridWarp, this is a pair of grids of curved lines (Bézier curves), with the same number of columns
and rows. Each point of a grid has a position and four *tangents*, which bend the lines that leave
it. The image inside a cell of the source grid is stretched to fill the same cell of the destination
grid.

This diagram shows the path of the images through the plug-in.

```mermaid
flowchart LR
    S[Source] --> W1[Warp to the target grid]
    G1[Source grid] --> W1
    G2[Destination grid] --> W1
    D[Destination] --> W2[Warp to the target grid]
    G1 --> W2
    G2 --> W2
    W1 --> X[Dissolve by Mix]
    W2 --> X
    X --> B[Background outside the grid]
    B --> M[Mask]
    M --> O[Output]
```

With **Output** at its default, **Source Warped**, only the upper path is used, and the target grid
is the destination grid. With **Morph**, both paths are used, and the target grid is somewhere
between the two grids, as **Warp** says. (**Destination Warped** is the lower path alone, towards
the source grid.)

[The project](#the-project) says how to get the Natron project and the footage. The three effects
follow: [a still warp](#a-still-warp), [a warp that follows its
subject](#a-warp-that-follows-its-subject), which starts from the still one, and [a morph between
two shots](#a-morph-between-two-shots). The [advanced topics](#advanced-topics) can be read in any
order, and [Common mistakes](#common-mistakes) goes from symptoms to remedies. You need to know how
to build a node graph, use the viewer and move in the timeline, but nothing about warping. The steps
are written for Natron 2.6; the parameters are the same in other OpenFX hosts.

## The project

The footage is three pieces of [*Big Buck Bunny*](#ref-film), a short film (see
[Credits](#credits)). Each piece has 25 frames of 640 by 360 pixels: `turn`, where the rabbit turns
its head to us, `glare`, where it is angry, and `squirrel`, where a squirrel leans to the camera.

![Three frames side by side: a white rabbit in front of a blue sky, the grey rabbit frowning in front of a tree, and a brown squirrel next to a pink butterfly](doc/tutorial/footage.jpg)

*The three shots: `turn` (frame 25), `glare` and `squirrel` (frame 11).*

The Natron project, `gridwarp-tutorial.ntp`, has a backdrop for the footage, one for each effect and
one for the advanced topics. It comes in `gridwarp-tutorial.zip`, with the script
`download-footage.py`, which downloads the frames from [Xiph.org's media server](#ref-frames) (about
19 MB) and checks them. Natron makes and publishes that file with each Natron 2.6 release, at
<https://github.com/NatronGitHub/Natron/releases/download/tutorials-2.6/gridwarp-tutorial.zip>, with
its SHA-256 checksum in `gridwarp-tutorial.zip.sha256` next to it. Natron's weekly builds publish it
too, as `Natron-RB-2.6-tutorials-gridwarp-tutorial.zip` on the [testing
release](https://github.com/NatronGitHub/Natron/releases/tag/natron_testing): rename that one
`gridwarp-tutorial.zip` for the commands below. Unzip the file, then run the script in the folder
that it made, with Python 3.8 or later. (The Python of the python.org installer for macOS first
needs its `Install Certificates.command`, in its folder of the Applications folder, run once.)

```bash
unzip gridwarp-tutorial.zip -d gridwarp-tutorial
cd gridwarp-tutorial
python3 download-footage.py
```

If the media server doesn't answer, run the script again later: it keeps the files that it has.

In the Windows Command Prompt:

```bat
mkdir gridwarp-tutorial
tar -xf gridwarp-tutorial.zip -C gridwarp-tutorial
cd gridwarp-tutorial
py download-footage.py
```

Until a release has the zip file, or if you prefer, make the project yourself with the script
[doc/tutorial/make_project.py](doc/tutorial/make_project.py) and NatronRenderer, Natron's
command-line renderer. This needs a Natron 2.6 whose plug-ins include GridWarp, such as a recent
[weekly build](https://github.com/NatronGitHub/Natron/releases/tag/natron-weekly). NatronRenderer is
`Natron.app/Contents/MacOS/NatronRenderer` on macOS, `NatronRenderer` at the top of the installation
folder on Linux, and `bin\NatronRenderer.exe` in it on Windows. Run it in an empty folder: it writes
the project and `download-footage.py` there. In the commands below, replace each `<...>`, brackets
included: `<NatronRenderer>` with its full path, and `<openfx-misc>` with the path of a checkout of
openfx-misc.

```bash
"<NatronRenderer>" -t "<openfx-misc>/Distortion/doc/tutorial/make_project.py" </dev/null
python3 download-footage.py
```

In the Windows Command Prompt, write `<nul` instead of `</dev/null`, and `py` instead of `python3`.

Open the project in Natron to look at the finished effects, or render them to the `renders` folder,
from the folder of the project. The first command writes the moving effects, and the second one the
still ones, on frame 25:

```bash
"<NatronRenderer>" -w WriteFollow -w WriteMorph 1-25 gridwarp-tutorial.ntp </dev/null
"<NatronRenderer>" -w WriteSmile -w WriteLines -w WriteMaskMiddle -w WriteMaskCorner -w WriteStmap 25 gridwarp-tutorial.ntp </dev/null
```

To follow the steps, add your own GridWarp nodes next to the finished ones, connected to the same
Read nodes. Positions are given as (x, y) in pixels from the bottom left of the image, as Natron
shows them below the viewer when the pointer is over it. They need not be exact.

## A still warp

The aim is a wider smile on the last frame of `turn`. Go to frame 25, create a GridWarp node (in the
Transform group), connect its Source input to the Read node of `turn`, and view it. Its controls are
in the settings panel, and the ones used most are also above the viewer. A new node has a grid of 5
by 5 points over the whole image. Its lines are far from the mouth, so replace it by a smaller one.

1. **Uncheck Auto Key.** This warp is for a single frame, and needs no keys.
2. **Draw the grids over the muzzle.** Set **Tool** to **Draw Boundary** and drag a rectangle from
   (240, 140) to (400, 244), from the chest to the eyes. Both grids are now regular grids of
   **Divisions** by **Divisions** points (5 by default) over it. Set **Tool** back to **Edit**.
3. **Show both grids, and zoom in.** Check **Source Visible**. Until now only the destination grid
   was shown, in blue; the source grid is pink, and is under it. A point that is at the same place
   in both grids moves in both, so nothing is warped yet: this is how the lines are put on the
   features. The mouth is only 73 pixels wide, so zoom in on it.
4. **Put the points on the features.** Drag the points as in this table. Columns and rows are
   counted from the bottom left: **Label Points** writes them next to the selected points. The
   points on the border of the grid stay where they are.

   | Feature | Column, row | Position |
   |---|---|---|
   | Left corner of the mouth | 2, 3 | (284, 203) |
   | Middle of the lips | 3, 3 | (324, 194) |
   | Right corner of the mouth | 4, 3 | (357, 203) |
   | Left cheek | 2, 4 | (282, 225) |
   | Bottom of the nose | 3, 4 | (324, 219) |
   | Right cheek | 4, 4 | (360, 225) |

5. **Move the destination grid alone.** Uncheck **Source Visible**: a hidden grid can't be edited.
   Drag the left corner of the mouth to (274, 212), and the right one to (367, 212), 10 pixels
   outwards and 9 up. The image is rendered again each time the button is released.

For small moves, select points and press the keys 4, 6, 8 and 2 of the numeric keypad: they move the
selection by one pixel, or by 10 with shift.

![Four close-ups of the rabbit's muzzle: the original with a small smile, the same with a pink grid whose lines follow the mouth and the nose, the result with a wide smile, and the same with a blue grid pulled up at the corners of the mouth](doc/tutorial/still.jpg)

*Top: the original, and the source grid on its features. Bottom: the result, and the destination
grid.*

To compare them in the viewer, switch **Output** between **Source** and **Source Warped**.

The warp stops at the neighbours of the points that moved. The cheeks, the nose and the middle of
the lips are at the same place in both grids and hold the image there, and so does the border.
Between them and the corners of the mouth, the image is stretched smoothly.

If a line doesn't follow a feature between two points, bend it: click a point to select it, then
drag the end of one of its tangents. With both grids visible, this too changes both grids where they
are the same.

## A warp that follows its subject

In the shot, the rabbit turns to us and moves to the left, so a still warp would leave its mouth
after a few frames. Its grids have to move with the head. As the two differ by two points only, most
of the work is done on both at once.

Start from the still warp (or from a copy of it), on frame 25.

1. **Set the first key.** Check **Auto Key**, so that each edit sets keys at the current frame. In
   the settings panel, press **Set Key** in both the **Source Grid** and the **Destination Grid**
   groups: all the points are now keyed on frame 25, with their tangents.
2. **Look at the shot without the warp.** Set **Output** to **Source**. The source grid must be
   fitted to the mouth of the shot, and in the warped image the mouth is elsewhere. **Auto Visible**
   now shows the source grid alone, so check **Destination Visible** too: the two grids must move
   together.
3. **Go to frame 19 and select both grids.** Drag a rectangle around them, from an empty place. A
   box appears around the selected points (**Transform Handle**).
4. **Move the grids to the mouth.** Turn the box with the handle above it until the grid has the
   angle of the mouth, and scale it with a corner while holding shift (both directions then scale
   alike). Then drag any of the selected points: they all move. Stop when the corners of the mouth
   in the pink grid are on those of the image.
5. **Adjust what the box can't do.** Press Escape to clear the selection, then drag the middle of
   the lips and the bottom of the nose to their places: as the head turns, they slide sideways
   between the other points.
6. **Do the same on frames 13, 7, 4 and 1.** Each time, the grids start from where the last key left
   them. This table has the positions of the points in the source grid, and, for the next step, that
   of the right corner in the destination grid.

   | Frame | Left corner | Right corner | Lips | Nose | Right corner, destination grid |
   |---|---|---|---|---|---|
   | 25 | (284, 203) | (357, 203) | (324, 194) | (324, 219) | (367, 212) |
   | 19 | (289, 202) | (360, 197) | (330, 188) | (331, 212) | (370, 205) |
   | 13 | (305, 194) | (373, 182) | (348, 178) | (349, 201) | (382, 187) |
   | 7 | (341, 183) | (405, 161) | (387, 164) | (391, 186) | (411, 163) |
   | 4 | (362, 185) | (427, 166) | (413, 168) | (416, 192) | (430, 168) |
   | 1 | (373, 197) | (434, 181) | (421, 183) | (424, 207) | (437, 183) |

7. **Tone the effect down where the subject turns away.** Set **Output** back to **Source Warped**
   to judge the smile. On frames 13, 7, 4 and 1 the right corner of the mouth is seen from the side,
   and its full lift would be too much. Drag that point of the destination grid, the only grid shown
   now, to the position in the last column. It keeps 80 % of its lift on frame 13, 50 % on frame 7,
   and 30 % on frames 4 and 1.

![Natron's viewer with GridWarp's controls above the image; both grids are selected, in a box with handles, and lie to the left of the rabbit's mouth](doc/tutorial/viewer.jpg)

*Step 4 on frame 7: the grids are still where the key of frame 13 left them.*

![Three rows of four frames: the rabbit turning its head, the same with the source grid on its mouth, and the same with a wider smile](doc/tutorial/follow.jpg)

*Frames 1, 7, 13 and 19: the shot, the source grid, and the result.*

GridWarp asks for linear interpolation, so between two keys each point goes straight, at a constant
speed. Choose the key frames from that: put keys where the motion starts, stops or changes
direction, here every six frames and one more on frame 4, where the head gains speed. Then play the
result, and add a key where the warp drifts off the subject, which is most likely halfway between
two keys.

Make the source grid follow the subject on every frame before you refine the effect in the
destination grid. A smile that slides on the face is a problem of the source grid.

## A morph between two shots

A morph has two subjects, one in each input. Here the angry rabbit of `glare` turns into the
squirrel. The images must have the same format, and the subjects should do something similar at the
same time: if needed, move, scale or retime the shots first. In these shots, both characters look at
the camera. The rabbit is almost still, and the squirrel turns its head, so its grid needs a few
keys.

1. **Connect both shots.** Create a GridWarp node, with `glare` in Source and `squirrel` in
   Destination. Uncheck **Auto Key**, and set **Divisions** to 7. Leave the grids over the whole
   image: outside them the output is the background, which would not dissolve with the rest.
2. **Fit the source grid to the rabbit.** Set **Output** to **Source**. With **Auto Visible** on,
   the viewer now shows the source grid alone. Go to frame 5, where the morph starts. Select the 5
   by 5 points inside the border with a rectangle: their box appears. Scale it by a corner, without
   shift, until these points span about 100 by 120 pixels. Then drag one of them to move them all
   over the middle of the head, with the lower left one near (240, 115). Scaling the box also scales
   the tangents. Rather make it too small than too large: tangents that stay too long [fold the
   image](#folds-and-tangents). Then press Escape and drag the points to the features. Each of the
   five inner rows is one feature: from the bottom, the chin, the mouth, the nose, the eyes and the
   top of the head. In each row, the first and last points are on the outline of the head, the
   middle one is on its axis, and the two others are on the eyes, or beside the nose and the mouth.
3. **Fit the destination grid to the squirrel.** Set **Output** to **Destination**: the destination
   grid alone is shown. Go to frame 17, where the morph ends. Here too, first select the inner
   points, scale their box until they span about 145 by 150 pixels, and move them over the middle of
   the head, with the lower left one near (130, 65). Then press Escape and place the same points on
   the same features. A point that is on the left eye of the rabbit must be on the left eye of the
   squirrel. Last, look at the lines around the nose, the mouth and the chin, where the points are
   closest. If a line runs back over itself or crosses its neighbour, the image folds there: click
   the point at one end of that line, drag the end of its tangent along the line halfway towards the
   point, and do the same at the other end.

![The heads of the rabbit and of the squirrel, each with a grid; in both, the lines go through the eyes, beside the nose and the mouth, and along the outline of the head](doc/tutorial/morph-grids.jpg)

*The source grid on frame 5 of `glare`, and the destination grid on frame 17 of `squirrel`. The
outer lines go on to the border of the image. To compare the positions, or to start from finished
grids, open `GridWarpMorph` in the project.*

4. **Follow the squirrel's head.** Still on frame 17, press **Set Key** in the **Destination Grid**
   group, and check **Auto Key**. Go to frame 11, select the inner points, and drag one of them to
   move them all about 10 pixels to the right. Press Escape, and put the eyes, the nose and the
   mouth back on the features: they move more than the outline, as the head turns. Do the same on
   frame 5. The eyes are closed on that frame: put their points on the lids. The nose moves by 37
   pixels between frames 5 and 17. Without these keys, the morph would show two noses.
5. **Animate the morph.** Set **Output** to **Morph**. On frame 5, set **Warp** and **Mix** to 0 and
   give both a key (right-click the parameter, **Set Key**). On frame 17, set both to 1. The output
   is the rabbit's shot, untouched, up to frame 5, and the squirrel's from frame 17 on.
6. **Check the frames in between.** Step through frames 6 to 16. Each feature must be single: two
   noses mean that the points of the nose are not at the same spot of the nose in the two images. A
   crease is a small fold, which the lines may not show: as in step 3, shorten the tangents around
   it. Go back to **Source** or **Destination** for these corrections, and edit the destination grid
   on its keys, frames 17, 11 and 5, not in between.

![A frame in the middle of the morph, where the rabbit and the squirrel share one face, next to a plain dissolve where the two heads show through each other; below, four other frames of the morph](doc/tutorial/morph.jpg)

*Top: frame 11 of the morph, and a dissolve of the same frames without a warp. Bottom: frames 5, 8,
14 and 17 of the morph.*

What has no counterpart in the other image, such as the tree and the butterfly here, just dissolves.
If this shows too much, isolate the subjects first (with a key or a roto), morph them alone, and put
the result over a dissolve of the backgrounds.

**Warp** and **Mix** need not move together: with the keys of **Warp** on frames 5 and 15, and those
of **Mix** on frames 7 and 17, the shape starts to change before the dissolve does.

## Advanced topics

### What gets a key

Each point has five animated parameters, its position and four tangents, and each can have its own
keys. With **Auto Key** on, an edit sets keys on the points that were edited, with their tangents,
and on no other. A point that is edited on one frame only has a single key, and doesn't move. That
is why the animated warp begins with **Set Key** on both grids. Moving the whole grid keys every
point again.

With **Auto Key** off, an edit changes the value on every frame, unless what was dragged is already
animated: then it gets a key. **Delete Key** removes the keys of the current frame from all the
points of its grid.

### A warp that comes in gradually

**Warp** and **Mix** act on the **Morph** output only. To let the smile appear over some frames, set
**Output** to **Morph** and leave **Mix** at 0, with nothing connected to Destination. The output is
then the Source, warped by the fraction **Warp** of the way: at 0 it is the unchanged image, at 1
the full warp, and keys on **Warp** animate the change. The grids keep their own keys, so this works
on the warp that follows the head too.

### Lines close to the features

A point that moves takes the image along up to the next lines on each side. On the grid that a new
node starts with, they are 160 pixels apart in this image, more than twice the width of the mouth.
This figure shows the smile made by dragging three points of that grid to the mouth.

![Close-ups of the mouth: the line of the grid runs back over itself on each side of the lips; the lip is torn there in the result; next to it, the smooth result of the grid drawn over the muzzle](doc/tutorial/lines.jpg)

*The destination grid made from the default one, over the original image; its result, with a fold on
each side of the lips; and the result of the first section. The grid is `GridWarpLines` in the
project.*

There are three ways to have lines where they are needed:

- **Draw Boundary** suits a local change, as above. It replaces both grids and their keys, so do it
  first.
- **Insert**, another **Tool**, adds one line where you click, across the line that you click: click
  a column's line to add a row, and a row's line to add a column. The other lines keep their shape
  and the warp does too, so this can be done at any time. To confine a change, add a line on each
  side of it, and leave the points of these lines at the same place in both grids. **Subdivide
  Columns**, **Subdivide Rows** and **Subdivide Both** add a line between every two selected ones.
- **Divisions** changes the number of all the lines. On an edited grid, it cuts the existing curves
  again, and keeps the warp closely.

Use as few lines as the shape needs: every point has to be placed, and keyed.

### Folds and tangents

The image folds, with a sharp crease or a torn edge, where a line runs back over itself. This
happens even when the points are in the right order, because of the tangents. Take two neighbouring
points at a distance $d$, whose tangents point at each other with lengths $a$ and $b$. The curve
between them goes backwards somewhere if

```math
a + b - \sqrt{a b} > d
```

With equal tangents, this is when they are longer than the distance. With unequal ones, it is never
the case as long as both are shorter than the distance, which is the rule to remember.

A regular grid has tangents of a third of the distance between its points, and dragging a point does
not change its tangents. Two points can therefore come as close as a third of their first distance,
and no closer. In the figure above, the tangents of the points of the mouth are horizontal and 53
pixels long, and these points are only 50 and 43 pixels apart in that direction.

To avoid folds, scale the points with the box of **Transform Handle** rather than dragging them
together one by one: it scales their tangents too, which is why the morph above starts with it. You
can also shorten the tangents by hand.

### Following a track

When the subject moves as a rigid whole, a tracker can do the work of the keys. The **Source
Transform** group moves the source grid, and, as **Use Source Transform** is on by default, the
destination grid too, so the whole warp moves. In Natron:

1. [Track](#ref-tracking) two points of the subject, or more, with a Tracker node connected to the
   shot.
2. In its **Transform** tab, set **Motion Type** to **Match-Move** and **Transform Type** to
   **Transform**, and set **Reference Frame** to the frame where the grids were drawn: the warp
   stays where it is on that frame. The GridWarp node stays connected to the shot, not to the
   Tracker.
3. [Link](#ref-link) four parameters of the **Source Transform** group to those of the same name in
   the Tracker: **Translate**, **Rotate**, **Scale** and **Center**. Right-click the parameter of
   the Tracker and choose **Copy** > **Copy Link (all dimensions)**, then right-click the one of
   GridWarp and choose **Paste Link (all dimensions)**. **Copy Link** alone links only x or only y.
   **Rotate** has a single value, and its menu has only **Copy Link** and **Paste Link**.

A head that turns, as in this shot, is not rigid in the image, and is better followed with keys.

### Masks

The **Mask** input (or a channel of the Source, with **Mask Channel from Source**) limits the warp.
It does not weaken the movement: it dissolves the warped image with the unwarped one. A soft edge of
the mask is invisible where the warp moves nothing, and gives a double image where it moves
something.

![Three close-ups of the left corner of the mouth: sharp in the full smile; sharp too with a mask that fades on the nose line; pale and doubled with a mask that fades over the corner](doc/tutorial/mask.jpg)

*The smile without a mask; with a mask that fades through the middle of the lips, which stays in
place; and with one that fades through the corner of the mouth, which moves. The yellow lines are
where each mask starts and ends to fade, from 1 on the left to 0 on the right.*

So let the mask fade along lines that are the same in both grids. To weaken a warp in one area, move
its points instead. **Fringe** keeps the warp on the soft edges of the mask only: it is full where
the mask is 0.5, and zero where it is 0 or 1.

The mask is an alpha channel by default. In Natron, an RGB image counts as a mask of 0, and the warp
disappears without an error: choose its R, G or B channel in the menu next to the **Mask** checkbox,
and leave **Mask Channel** at A. In hosts without this menu, an RGB image gives an error or counts
as a mask of 1, depending on the host, and **Mask Channel** is what to change.

### Outside the grid

Outside the destination grid, or outside the grid in between for a morph, the output is the
**Background**: the unwarped Source by default, so that a small grid blends in, as in the first
section. This needs a grid border that is the same in both grids. If the border moves, the image is
cut there, and the cut is not antialiased. To move an outline, leave around it a row of points that
are at the same place in both grids.

In a morph, the area outside the grids stays the Source even when **Mix** is 1. Leave the grids over
the whole image, as above. With **On Black**, the outside is transparent, which gives the warped
part alone, to be merged over something else.

### Image quality

GridWarp samples the image once, with the **Filter**, Cubic by default. Two GridWarp nodes in a row
filter the image twice and soften it, so use one node with more lines where you can. Each cell is
drawn as small triangles, **Submesh Resolution** of them along each side: raise it if a strongly
bent line shows facets in a very large cell.

Where the source grid reaches out of the image, the pixels of the image border are repeated. Check
**Black Outside** to have black there instead.

### The same warp on another image

To apply a warp to several images, or to keep it as an image file, warp a *UV map* instead, an image
whose red and green channels hold the position of each pixel. The STMap plug-in then moves any image
according to it. In the project:

1. `IdentityUV`, a LensDistortion node connected to the shot and with **Output Mode** set to
   **STMap**, makes the map of an unchanged image.
2. `GridWarpUV`, with the grids of the smile, warps it.
3. `STMapSmile` has the shot in its Source input and the warped map in its UV input.

The result is the smile of the first section, up to small filtering differences. Write such a map to
a floating-point file: 8 bits are too few for positions. [Another page](#ref-distortion) explains
how STMap reads a map.

## Common mistakes

| Symptom | Cause and remedy |
|---|---|
| Dragging a point moves the grid but not the image | Both grids are visible and the point is at the same place in both. Hide or lock the source grid. |
| Dragging a point does nothing, or selects nothing | The grid is locked or hidden, or **Tool** is not **Edit**. |
| The warp is there on the first key only, then stays still | Only the edited points were keyed. Press **Set Key** for both grids on the first frame. |
| The warp slides on the subject between two keys | The motion is not straight there. Add a key in the middle. |
| A crease or a tear | A fold: tangents longer than the distance between two points. |
| The warp disappears when a mask is connected | In Natron, the mask is an RGB image: choose a channel in the menu next to **Mask**. |
| The whole face moves with the mouth | The nearest lines that don't move are too far. Insert lines around the area, or draw a smaller grid. |
| The keys are gone | **Draw Boundary** replaced both grids. Undo it, and use **Insert** to add lines to an animated grid. |
| **Warp** does nothing | It acts on the **Morph** output only. |
| Two noses in the middle of a morph | A point is not on the same feature in the two images, or a subject moves and its grid has no keys. |
| The source grid slides off the subject although it was fitted | It was fitted on the warped image. Set **Output** to **Source** first. |
| Part of the first shot stays after the morph | The grids don't cover the whole image. |
| A double image along the edge of a mask | The mask fades where the image moves. |

## Credits

All the images of this page are made from *Big Buck Bunny*: (c) copyright 2008, Blender Foundation /
www.bigbuckbunny.org. The film is published under the [Creative Commons Attribution 3.0
licence](#ref-licence). The frames were cropped, scaled and warped, and grids were drawn over them.

## References

- <a id="ref-film"></a>Big Buck Bunny, a short film by the Blender Foundation, 2008:
  [peach.blender.org](https://peach.blender.org/), with its licence in
  [About](https://peach.blender.org/about/).
- <a id="ref-frames"></a>The frames of the film at Xiph.org:
  [media.xiph.org/BBB/BBB-360-png](https://media.xiph.org/BBB/BBB-360-png/).
- <a id="ref-licence"></a>The Creative Commons Attribution 3.0 licence:
  [creativecommons.org/licenses/by/3.0](https://creativecommons.org/licenses/by/3.0/).
- <a id="ref-tracking"></a>Natron's guide, [Tracking and
  stabilizing](https://natron.readthedocs.io/en/rb-2.6/guide/compositing-tracking.html).
- <a id="ref-link"></a>Natron's guide, [Linking
  parameters](https://natron.readthedocs.io/en/rb-2.6/guide/getstarted-environment-anim.html#linking-parameters).
- <a id="ref-distortion"></a>[LensDistortion, IDistort and STMap: warping an image through a
  map](Distortion.md).
