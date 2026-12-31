# MatchGrade: a tutorial

## TL;DR

MatchGrade learns a colour grade from two clips and applies it to the first. Connect the clip to
grade to the **Source** input and the look to copy to the **Target** input, choose a **Task**, add
a few reference frames, press **Analyze Reference Frames**, compare the result with the Target, and
export the grade as a `.csp` 3D LUT or an ASC CDL. Choose **Match Graded Source** when the Target
is a graded copy of the same frames, and one of the two **Match Different Clip** tasks when it is
another shot.

## Summary

A grade is often made somewhere else: a colourist grades a few frames, a client sends a new
delivery of a shot that was already in the cut, or the next shot of a sequence has a look that the
current one must share. MatchGrade turns such examples into a grade that can be applied to the
whole clip, re-used on other shots, or exported for OpenColorIO.

The plug-in works in two phases. The *analysis* runs when you press **Analyze Reference Frames**:
it reads the Source and Target pixels of the reference frames and stores the grade inside the node,
as a 3D lookup table (LUT). The *render* then applies that stored grade to every Source frame,
without reading the Target again. Parameters that configure the analysis take effect only at the
next analysis, and the read-only **Status** field of the panel says when the stored grade is out of
date.

This tutorial walks through the three tasks on frames of the open movie *Tears of Steel*, which was
published twice, with its original grade of 2012 and with a regrade of 2013. The two releases give a
real "before and after" pair for **Match Graded Source**, and a different-shot pair whose correct
answer is known, so you can judge each task against the truth. On the regrade, the matched frame
comes within 8 code values of the 2013 frame on average, from 25 before the grade; on a different
shot, the match is only a plausible look, 15 code values from the truth. The last sections cover
the exports, then the tips and pitfalls: scene-linear plates and the log pre-LUT, masks, Auto
Detect, the iterations and the alignment.

## Introduction

The tutorial assumes that you can build a node graph in Natron, read image sequences and use the
viewer, but nothing about colour matching. Terms are defined where they first appear. The behaviour
of each control is specified in
[MatchGrade: the algorithm](MatchGrade.md),
which this tutorial links to when you want the details; its
[parameter table](MatchGrade.md#appendix-the-parameters)
lists every control with its default.

The first section presents the footage and the Natron project that holds the tutorial's node
graphs. Each of the next three sections is one walk-through, in the order you would meet them in
practice: **Match Graded Source** on a real regrade, then on a scene-linear camera plate with a
grade and a reframing that we make ourselves, then **Match Different Clip** and its Pitié variant
on two different shots. The section after them covers exporting, and the last one collects the
tips and pitfalls. The diagram below shows how to choose a task: first whether the Target shows
the same frames as the Source, then, for a different shot, which of the two methods to use.

```mermaid
flowchart TD
  Q1{"Does the Target show the same frames as the Source?"}
  Q1 -->|"yes, graded (maybe moved or resized)"| MGS["Match Graded Source"]
  Q1 -->|"no, a different shot"| Q2{"Which matters more?"}
  Q2 -->|"a fast match computed on the table"| MDC["Match Different Clip"]
  Q2 -->|"the published method, optionally exact per pixel"| PIT["Match Different Clip (Pitié)"]
```

## The footage and the project

*Tears of Steel* is a short film made by the Blender Foundation in 2012, whose images are published
under the [Creative Commons Attribution 3.0 licence](https://creativecommons.org/licenses/by/3.0/)
(see the [README of its footage](https://media.xiph.org/tearsofsteel/tearsofsteel-footage-exr/README.txt)).
Every figure of this tutorial is derived from it: Tears of Steel, (CC) Blender Foundation |
mango.blender.org. The figures are crops of its frames, scaled, and MatchGrade outputs made from
them; no footage is included with this page. The tutorial uses three sets of files from Xiph.org's
media server:

- The 2012 release: 1920 × 800, 8-bit PNG, one file per frame, named
  `graded_edit_final_NNNNN.png` in the
  [tearsofsteel-1080-png](https://media.xiph.org/tearsofsteel/tearsofsteel-1080-png/) directory,
  for example
  [frame 3850](https://media.xiph.org/tearsofsteel/tearsofsteel-1080-png/graded_edit_final_03850.png).
- The 2013 regrade: the same frames with the same numbers, aligned pixel for pixel, darker and with
  another colour balance, named `NNNNN.png` in the
  [tearsofsteel-1080bis-png](https://media.xiph.org/tearsofsteel/tearsofsteel-1080bis-png/)
  directory, for example
  [frame 3850](https://media.xiph.org/tearsofsteel/tearsofsteel-1080bis-png/03850.png). Its
  [README](https://media.xiph.org/tearsofsteel/tearsofsteel-1080bis-png/README.txt) says that it
  is derived from the regraded 4K render of the film, so it differs from the 2012 frames by a
  little more than a grade, as walk-through 1 shows.
- The ungraded camera footage: 1920 × 1012 half-float OpenEXR in scene-linear values, so a bright
  sky is well above 1 and a few dark pixels are slightly negative, named
  `<shot>/linear_hd/<shot>_NNNNN.exr` in the
  [tearsofsteel-footage-exr](https://media.xiph.org/tearsofsteel/tearsofsteel-footage-exr/)
  directory, for example
  [frame 100 of shot 01_2a](https://media.xiph.org/tearsofsteel/tearsofsteel-footage-exr/01_2a/linear_hd/01_2a_00100.exr).

The tutorial needs eleven files, about 34 MB (32 MiB): frames 3700, 3850, 3855 and 4000 of each
release, and frames 100, 300 and 500 of shot 01_2a. Frames 3700, 3850 and 4000 are three shots of
the church scene: the church interior, the old man's legs beside a rope on the stone floor (frame
3855 is a later frame of the same shot), and the old man from behind, facing a machine lit in gold.
Shot 01_2a shows two actors on a bridge in Amsterdam.

The node graphs of the three walk-throughs are in a Natron project, `matchgrade-tutorial.ntp`, in
the binary project format of Natron 2.6, which Natron 2.6.0 and later versions open. A Python
script, `download-footage.py`, downloads the eleven files from Xiph.org, checks them, and puts them
where the project reads them. Both come in `matchgrade-tutorial.zip`, which Natron makes and
publishes with each Natron 2.6 release, at
<https://github.com/NatronGitHub/Natron/releases/download/tutorials-2.6/matchgrade-tutorial.zip>,
with its SHA-256 checksum in `matchgrade-tutorial.zip.sha256` next to it. Natron's weekly builds
publish it too, as `Natron-RB-2.6-tutorials-matchgrade-tutorial.zip` on the
[testing release](https://github.com/NatronGitHub/Natron/releases/tag/natron_testing): rename that
one `matchgrade-tutorial.zip` for the commands below. Unzip the file, then run the script in the
folder that it made, with Python 3.8 or later. The Python of the python.org installer for macOS
first needs its `Install Certificates.command`, in its folder of the Applications folder, run once;
without it, the downloads fail with `CERTIFICATE_VERIFY_FAILED`. Then:

```bash
unzip matchgrade-tutorial.zip -d matchgrade-tutorial
cd matchgrade-tutorial
python3 download-footage.py
```

In the Windows Command Prompt, the same with the `tar` command that Windows 10 and later include
(or Explorer's Extract All, to unzip the file into a `matchgrade-tutorial` folder), and with `py`,
the Python launcher of the python.org installer (or `python`, with the Microsoft Store's Python):

```bat
mkdir matchgrade-tutorial
tar -xf matchgrade-tutorial.zip -C matchgrade-tutorial
cd matchgrade-tutorial
py download-footage.py
```

Until a release has the zip file, or if you prefer, make the project yourself with the script
[doc/tutorial/make_project.py](doc/tutorial/make_project.py) and NatronRenderer, Natron's
command-line renderer. This needs Natron 2.6, whose installation has the openfx-misc and openfx-io
plug-ins that the script uses; until Natron 2.6.0 is out, use a build from
[Natron's weekly builds](https://github.com/NatronGitHub/Natron/releases/tag/natron-weekly).
NatronRenderer is not on the command path, so give its full path:
`Natron.app/Contents/MacOS/NatronRenderer` on macOS, `NatronRenderer` at the top of the
installation folder on Linux, and `bin\NatronRenderer.exe` in the installation folder on Windows.
Run it in an empty folder, then the download script from the same folder. In the commands below,
replace each `<...>`, brackets included: `<openfx-misc>` with the path of a checkout of openfx-misc,
and `<NatronRenderer>` with the full path of NatronRenderer, both kept in quotes, since a path such
as `C:\Program Files\Natron` contains spaces:

```bash
mkdir matchgrade-tutorial
cd matchgrade-tutorial
"<NatronRenderer>" -t "<openfx-misc>/MatchGrade/doc/tutorial/make_project.py" </dev/null
python3 download-footage.py
```

`make_project.py` needs no network access. It writes `matchgrade-tutorial.ntp`, a copy of
[doc/tutorial/download-footage.py](doc/tutorial/download-footage.py), the empty `footage` folders
and `matchgrade-tutorial.zip`, which holds the other three, in the current folder. While it runs,
NatronRenderer reports that the first frame of shot 01_2a cannot be loaded ("Cannot load frame"):
this is expected, since the frames are downloaded only afterwards. On Windows, the commands above
also run in Git Bash, with the paths written with `/` (such as `"C:/Program
Files/Natron/bin/NatronRenderer.exe"`) and with `py` instead of `python3` for the Python of
python.org. In the Command Prompt, which has no `/dev/null`, the last two lines are (with `python`
instead of `py` for the Microsoft Store's Python)

```bat
"<NatronRenderer>" -t "<openfx-misc>\MatchGrade\doc\tutorial\make_project.py" <NUL
py download-footage.py
```

The project reads every file through Natron's `[Project]` variable, the folder of the `.ntp` file,
and holds no absolute path, so it opens wherever it is put, as long as the frames sit in the
`footage` folder next to it:

```text
matchgrade-tutorial.ntp
footage/2012/graded_edit_final_03700.png ... graded_edit_final_04000.png
footage/2013/03700.png ... 04000.png
footage/01_2a/01_2a_00100.exr ... 01_2a_00500.exr
```

The project has one backdrop per walk-through, with its Read nodes, the nodes that the walk-through
adds, and its MatchGrade nodes with their reference frames already set. It holds no analysis: press
**Analyze Reference Frames** in each MatchGrade node, as the walk-throughs do (in walk-through 2,
after **Align Target to Source** on frame 100), and connect a viewer to see the results. The steps
below build the same graphs from scratch, if you prefer. Each Read node holds only the frames that
were downloaded, so type the frame number into the viewer's current frame box rather than playing
the sequence: the frames in between are missing.

With Natron's default colour settings, a Read node reads these 8-bit PNG files as sRGB and
converts them to linear values between 0 and 1, and reads the OpenEXR files as they are, in linear;
the viewer shows both through its sRGB display transform. Keep these defaults: MatchGrade then
works on linear values in every walk-through.

![The same frame of the old man's legs beside a rope, in its bright 2012 grade and in its darker
2013 regrade, and an ungraded camera plate of two actors on a bridge, with trees and houses behind
them.](doc/tutorial/footage.jpg)

*Left to right: frame 3850 in the 2012 release and in the 2013 regrade; shot 01_2a of the camera
footage, frame 100, as the viewer shows it. Tears of Steel, (CC) Blender Foundation |
mango.blender.org.*

The figure above shows the three kinds of footage. The two releases differ at a glance: the 2013
regrade is darker, with deeper shadows, and on frame 3850 its pixels differ from the 2012 ones by
24 code values on average, on a scale of 0 to 255. The camera plate looks flat and pale, as
ungraded footage does through a plain sRGB display transform.

## Walk-through 1: reproducing a regrade

In **Match Graded Source**, the Target is a graded version of the Source: the same frames, pixel
for pixel, with another grade. Every pixel then gives a pair of colours, before and after, and
MatchGrade fits a 3D LUT that takes each Source colour to its Target colour. A 3D LUT is a cube of
nodes laid over the Source's colour range, here 32 per axis (**LUT Resolution**); each node stores
the graded colour of its position, and the render interpolates between the eight nodes around each
pixel. Unlike a CDL, which has ten numbers, a 3D LUT can represent almost any grade, including hue
shifts that depend on brightness or saturation.

Here we play the part of a compositor who has worked on the 2012 frames of the church scene and
receives the 2013 regrade of the scene. The aim is to apply the new grade to our own versions of
its shots. The 2013 regrade happens to be close to one grade for the whole scene, so one MatchGrade
node, analysed on one frame of each of its three shots, serves the scene. The diagram shows the
node graph: each release is read by its own Read node, the 2012 frames feed the Source input and
the 2013 frames the Target input, and the viewer compares MatchGrade's output with the 2013 frames.

```mermaid
flowchart LR
  A["Read: 2012 frames"] -->|Source| M["MatchGrade"]
  B["Read: 2013 frames"] -->|Target| M
  M -->|"viewer input 1, shown as A"| V["Viewer"]
  B -->|"viewer input 2, shown as B"| V
```

1. **Connect the inputs.** Press Tab in the node graph, type MatchGrade and create the node (it is
   also in the Color menu). Connect the 2012 Read node to its **Source** input, the 2013 Read node
   to its **Target** input, and the MatchGrade node to the viewer's first input.
2. **Choose the Task.** Leave **Task** at **Match Graded Source**, the default, and **Analysis** at
   **Analyze Reference Frames**.
3. **Check the inputs.** Set **Output** to **Source**, then to **Target**, to see each input through
   the node. The Target must show the same picture as the Source; if it is moved, resized or
   letterboxed, see [walk-through 2](#walk-through-2-a-scene-linear-plate-and-a-reframed-grade).
4. **Set the reference frames.** A new node has no reference frame, and **Analyze Reference
   Frames** stays disabled until it has one. Go to frame 3700 and press **Add Current Frame** under
   **Source Reference Frames**; do the same on frames 3850 and 4000, or type `3700 3850 4000` into
   the **Source Reference Frames** field. In this task the Target is read on the same frames.
   Choose frames that, together, show every kind of colour in the scene: the darkest shadows, the
   brightest highlights, skin, the saturated colours. The grade is only learned where the
   reference frames have pixels; colours that never appear in them are filled from their
   neighbours in the table, and colours beyond their range are extrapolated
   ([the fill](MatchGrade.md#55-the-fill),
   [the extension](MatchGrade.md#41-linear-pre-lut)).
5. **Analyze.** Set **Output** back to **Matched** and press **Analyze Reference Frames**. The
   **Status** field then reads "Match Graded Source, Logarithmic pre-LUT, LUT Resolution 32: 1389 of
   32768 nodes trusted.": the task, the pre-LUT that **Auto Detect** chose (the scale of the table,
   which walk-through 2 explains), and how many nodes of the table had enough pixels to be learned
   directly. A small share is normal: the frames cover only a part of the colour cube, and the fill
   extends the grade to the rest. When the analysis fails, the field gives the reason instead, such
   as an empty mask or clips of different formats.
6. **Check the result.** Connect the 2013 Read node to the viewer's second input. In the viewer's
   top bar, choose input 1 (MatchGrade) in the **A** menu and input 2 (the 2013 Read node) in the
   **B** menu, and set the operator between them to **W-Under** (a wipe): dragging the wipe's handle
   then compares the Matched output with the Target. Then go to frame 3855, which was not a
   reference frame: it should still match, since the grade is the same across the scene's shots. For
   a number, add a Merge node with its **Operation** set to **difference**, MatchGrade on its A
   input and the 2013 frames on its B input, and view it.

![Three crops of the old man's legs beside the rope: brighter in the 2012 release, then MatchGrade's
output and the 2013 regrade, darker, with nearly the same colours.](doc/tutorial/regrade.jpg)

*Frame 3855, which is not a reference frame: the 2012 release (left), MatchGrade's output (middle)
and the 2013 regrade (right). Tears of Steel, (CC) Blender Foundation | mango.blender.org.*

The figure shows frame 3855 after the analysis. MatchGrade's output has the regrade's darker floor
and deeper shadows: on this frame it differs from the 2013 frame by 8 code values on average, where
the 2012 frame differed by 25. What remains is mostly not a colour change. The 2013 frames come
from a new 4K render, so their fine detail is a little sharper, and the top right corner of this
shot is darker and more contrasted in 2013, a change that depends on the position in the frame.
No colour grade can reproduce either: MatchGrade keeps the 2012 frame's detail, and grades every
pixel of a given colour the same way.

7. **Try the CDL.** Set **Transform** to **CDL**. After every analysis MatchGrade also fits a CDL
   ([the American Society of Cinematographers' Color Decision List](MatchGrade.md#45-the-cdl-render):
   a slope, an offset and a power per channel, and one saturation) to the table, and the read-only
   **cdlError** gives its error per channel, here about 0.020, 0.015 and 0.012. A CDL is easy to
   carry to any grading tool, but it cannot follow a grade that bends colours in ways other than
   its ten numbers allow: on frame 3855, the CDL output differs from the 2013 frame by 12.5 code
   values on average, against 8 for the 3D LUT. You can edit **Slope**, **Offset**, **Power** and
   **Saturation** by hand, turn on the **Lock** of the terms you want to keep, and press
   **Recalculate CDL** to refit the other terms with the locked ones held at your values. The fit
   starts the unlocked terms from slope 1, offset 0, power 1 and saturation 1, so an unlocked term
   that you edited by hand is replaced by the fit
   ([the CDL fit](MatchGrade.md#8-the-cdl-fit)).

One grade served this scene because the regrade treated its shots alike. A colourist often grades
shot by shot, and a LUT learned on the church scene will not fit the bridge scene at the start of
the film: give each scene its own MatchGrade node and its own reference frames, or each shot when
the colourist graded shot by shot. When the grade really changes from frame to frame, set
**Analysis** to **Auto-analyze Per Frame**: each rendered frame is then analysed on its own, from
its own pixels, but the result is not stored, renders as a 3D LUT only, and cannot be exported
([reference frames and the per-frame mode](MatchGrade.md#9-reference-frames-and-auto-analyze-per-frame)).

## Walk-through 2: a scene-linear plate and a reframed grade

The first walk-through worked on display images, whose values lie between 0 and 1. Camera plates in
a compositing script are usually scene-linear instead: their values are proportional to the light,
so a sky may reach 7 while the shadows sit near 0.01. This walk-through grades such a plate
ourselves, so that the truth is known, and moves the graded copy, as a delivery that was
reformatted or stabilised would be.

1. **Make the pair.** Read shot 01_2a of the camera footage (frames 100, 300 and 500). Branch it:
   one branch is the Source as it is. On the other, add a Grade node with **Gain** (1.3, 1.05,
   0.8), **Lift** 0.002 and **Gamma** (1, 1, 1.1), a warmer and slightly lifted look; then a
   ColorCorrect node whose **Saturation** in its **Highlights** group is 0.6, which takes colour
   out of the bright values only, something that a CDL cannot do; then a Transform node with
   **Scale** 1.02 and **Translate** (7, −4) around its default centre, the middle of the frame;
   then a Crop node with **Bottom Left** (40, 40) and **Size** (1840, 932), which removes 40 pixels
   on each side. The Crop's output is the Target, and the ColorCorrect's output is the truth that
   MatchGrade should find.
2. **Connect and choose the Task.** As in walk-through 1: the plate to **Source**, the Crop to
   **Target**, and **Task** on **Match Graded Source**.
3. **Align the Target.** The pixels no longer correspond, so go to frame 100, turn **Crop Target**
   on and press **Align Target to Source**, which estimates on the frame that the viewer shows. It
   estimates a scale per axis and a translation (no rotation), checks that the estimate is
   trustworthy, and writes it into the **Scale** and **Translation** parameters; **Crop Target**
   limits the analysis to the part of the picture that both clips show. Here the **Status** field
   reads "Aligned: Scale 0.980385, 0.98038, Translation 11.9604, 13.8405.": the scale is 1/1.02,
   and the translation is the Transform's (7, −4) seen from the Source, combined with the scale
   around the middle of the frame. When a check fails, the
   field says which, and the parameters keep their values: the alignment never applies an estimate
   that it does not trust. You can also type **Scale** and **Translation** by hand
   ([the alignment](MatchGrade.md#10-align-target-to-source)).
4. **Check the alignment.** Turn **Show Aligned Target** on: the node then outputs the Target as
   the analysis sees it, resampled onto the Source's grid, black where it has no data. Wipe it
   against the Source; edges should not move across the wipe. Turn it off again.

![The bridge plate split in two at the middle: on the left the ungraded Source, on the right the
aligned, graded Target, warmer, with a black border at its top, bottom and right where the crop
removed the picture; the railings continue across the split.](doc/tutorial/aligned-target.jpg)

*Show Aligned Target (right half) wiped against the Source (left half) on frame 100 of shot 01_2a.
Tears of Steel, (CC) Blender Foundation | mango.blender.org.*

In the figure, the railings and the bridge run straight across the wipe, which is what a correct
alignment looks like; a wrong one would break them at the split. The black border of the right half,
at its top, bottom and right, is the part of the frame that the Crop removed from the Target, which
**Crop Target** leaves out of the analysis.

5. **Set the reference frames and Analyze.** Type `100 500` into **Source Reference Frames** (or
   add frames 100 and 500 with **Add Current Frame**), leave **Pre LUT** on **Auto Detect**, and
   press **Analyze Reference Frames**. The read-only **Pre LUT Used** shows what Auto Detect chose:
   here **Logarithmic**, which suits a plate whose values spread over several stops.
6. **Compare with the truth.** Go to frame 300, which was not a reference frame, and wipe the
   Matched output against the ColorCorrect node, before the Transform. Set **Pre LUT** to
   **Linear**, analyse again and compare: with the linear pre-LUT the 32 nodes per axis are spread
   evenly between the darkest and the brightest value, so a few nodes cover everything below 1 and
   the shadows show the difference first.

![Two error maps of the bottom left of the bridge plate, the railings and the man's legs: with the
linear pre-LUT, the legs and the railings show as grey shapes; with the log pre-LUT, the map is
nearly black.](doc/tutorial/prelut-error.png)

*The error of the Matched output against the truth on frame 300, in the dark bottom left corner of
shot 01_2a, the error multiplied by ten, with Pre LUT on Linear (left) and on Logarithmic (right).
The error is the mean absolute difference of the R, G and B values as the viewer shows them. Tears
of Steel, (CC) Blender Foundation | mango.blender.org.*

The figure shows where the two pre-LUTs differ. With the linear pre-LUT, the man's jeans and the
dark railings, whose values lie well below 1, are visibly wrong; with the log pre-LUT the error is
nearly invisible even multiplied by ten. On the whole frame, the error is 1.1 code values on
average with the linear pre-LUT, and 0.2 with the log one. The *pre-LUT* is the scale on which the
table's nodes are placed. With **Linear**, they are at equal steps of linear value; with
**Logarithmic**, they are at equal steps of the Cineon log code, which puts many more of them in
the dark values, where a grade on scene-linear values changes fastest. The interpolation between
nodes is done in linear values in both cases, so the choice changes where the table is precise,
not the kind of grade it can hold
([the log pre-LUT](MatchGrade.md#42-log-pre-lut),
[Auto Detect](MatchGrade.md#7-auto-detect)).

## Walk-through 3: matching a different shot

The first two walk-throughs had a Target that showed the same frames as the Source. When the
Target is another shot, no pixel corresponds to another, and only the colour *distributions* can be
matched: the proportions of dark and bright, warm and cool, saturated and grey. The result is a
plausible grade, not the grade, and it is only as good as the similarity of the two shots' content:
a shot full of sky matched to a shot full of grass will turn the sky green.

Our pair is two shots of the church scene: the Source is frame 3850 of the 2012 release, the old
man's legs beside the rope, and the Target is frame 4000 of the 2013 regrade, the old man from
behind, facing the golden machine. The 2013 version of frame 3850 is the answer to compare with.

### Match Different Clip

1. **Connect the inputs.** Create a new MatchGrade node, so that the reference frames of
   walk-through 1 don't get in the way, and connect **Source** to the 2012 Read node and **Target**
   to the 2013 one.
2. **Choose the Task.** Set **Task** to **Match Different Clip**. The panel then shows **Target
   Reference Frames**, with its own **Add Current Frame** and **Remove Current Frame** buttons.
3. **Set the reference frames of each clip.** The Source and the Target have their own reference
   frames, which need neither the same frame numbers nor the same count: go to frame 3850 and press
   **Add Current Frame** under **Source Reference Frames**, then go to frame 4000 and press **Add
   Current Frame** under **Target Reference Frames**. Look for frames whose content covers the
   picture in similar proportions.
4. **Analyze.** With the defaults, **Colourspace** on **RGB** and **Iterations** at 6, press
   **Analyze Reference Frames**. Each iteration matches the two clips' distributions along three
   directions of the colour cube at once, and the next iteration uses three other directions; one
   iteration in RGB matches the red, green and blue histograms on their own, and further iterations
   match more of the way the channels vary together
   ([Match Different Clip](MatchGrade.md#6-match-different-clip)).
5. **Check.** Compare the Matched output with the 2013 frame 3850 (the truth) and with the Target
   frame 4000 (the look). Try **Colourspace** on **YUV**, which separates brightness from colour,
   and on **LAB**, which measures colour closer to the way we see it; which one works best depends
   on the footage. Analyse again after each change.

![Four church frames in a grid: the bright 2012 Source of the legs and the rope; the dark 2013
Target of the old man facing a golden machine; MatchGrade's output, darker, with a golden rope; and
the 2013 version of the Source, close to it but with a pink rope.](doc/tutorial/different-clip.jpg)

*Top: the Source (2012, frame 3850) and the Target (2013, frame 4000). Bottom: MatchGrade's Match
Different Clip output and the truth (2013, frame 3850). Tears of Steel, (CC) Blender Foundation |
mango.blender.org.*

The figure shows both the strength and the limit of the method. The output takes the Target's dark
floor and contrast, and comes within 15 code values of the truth on average, from 24. But the rope
turns gold: the Target's brightest warm colours are the lights of the machine, which the Source
does not show, so the distribution match gives them to the brightest warm colours that the Source
has, the rope's. This is the different-content problem of the start of this section, on a small
scale.

### Match Different Clip (Pitié)

The third task solves the same problem with the method that François Pitié, Anil Kokaram and Rozenn
Dahyot published in 2005 ([Pitié et al. 2005](#references)) and refined in 2007
([Pitié et al. 2007](#references)), the *iterative distribution transfer*
([Match Different Clip (Pitié)](MatchGrade.md#12-match-different-clip-pitié)).
Matching a 1D distribution is easy: sort both, and send the value at each rank of the Source to
the value at the same rank of the Target, which is what matching two histograms does. Matching a 3D
colour distribution directly is hard. The method's idea is to reduce the 3D problem to a sequence
of 1D ones. Each iteration picks three perpendicular directions in the colour cube (six with
**Random** rotations, below), projects the Source and Target colours on each direction, matches
the 1D histograms, and moves every Source colour by the result. The next iteration picks other
directions. Seen along any single direction, the moved Source colours look a little more like the
Target's after each iteration, and the 2005 paper shows that, with enough iterations along varied
directions, the whole 3D distribution converges to the Target's.

Two refinements come from the 2007 paper. The directions are not random: a fixed sequence spreads
them as evenly as possible over the sphere, so that each iteration looks at the colours from an
angle the previous ones missed, and the default of 10 iterations is usually enough. And because
matching distributions can stretch the colours so much that grain and compression noise grow, the
paper adds a *regraining* step that keeps the new colours but restores the fine detail of the
original frame.

**Match Different Clip** applies the same idea to the 3D LUT: it moves the lattice's nodes, on
histograms with one bin per node, along a fixed table of directions. This task instead moves the
sampled pixels themselves, on 300 bins per direction, as the authors' own code does
([Pitié, colour-transfer](#references)), and it can apply the result exactly to each pixel instead
of through the table. It costs more analysis time and can match the distribution more closely; it
does not make the different-shot problem go away, and two shots with different content still give
a plausible grade, not the grade. The sources of openfx-misc include
[`MatchGrade/tests/idt_reference.py`](tests/idt_reference.py),
a readable NumPy implementation of the method that the plug-in is tested against, for
readers who want to see each step in code.

The task brings its own controls, shown only when it is selected.

1. Set **Task** to **Match Different Clip (Pitié)** in a new MatchGrade node with the same inputs
   and reference frames (the project's `MatchGrade (Pitié)` node), so that the previous node keeps
   its result for the comparison below.
2. Leave **Working Space** on **ACEScct**: the transfer then runs on log-encoded values
   ([ACEScct](#references)), which suits scene-linear plates. On display images such as these,
   **Linear**, which runs the method on the values as they are, as it was published, is worth a
   try ([the working space](MatchGrade.md#124-the-working-space)).
3. Leave **Iterations (Pitié)** at 10 and **Rotations** on **Optimised**, the fixed sequence of
   directions chosen so that few iterations suffice. **Random** uses six directions per iteration,
   a fixed set rotated at random from the second iteration on, drawn from **Seed**, at about twice
   the cost. A **Relaxation** below 1 takes smaller steps.
4. Press **Analyze Reference Frames** and compare with the truth, as above.
5. Set **Apply** to **Exact** to apply the transfer to each pixel instead of the baked 3D LUT. It
   avoids the table's interpolation error, at an estimated cost of half a second to a second per
   2K frame on one core; the exports always write the baked table
   ([the application](MatchGrade.md#126-the-application)).
6. If the match stretches the colours so much that the grain or compression noise gets stronger,
   turn **Regrain** on: it keeps the graded colours and restores the Source's fine detail.
   **Smoothness** sets how strongly, and a **Smoothness** of 0 turns the regraining off. It suits
   grades that keep the contrast; on a grade that changes the contrast it pulls the local contrast
   back towards the Source's. At any **Smoothness** above 0, an exactly flat area of the Source,
   such as a letterbox bar, a clipped highlight or a constant matte, takes the colour of its border
   rather than its own graded colour. And the regraining works on values encoded in sRGB and
   clipped to between 0 and 1, so on a scene-linear plate a channel outside that range keeps its
   graded value without regraining
   ([the regraining](MatchGrade.md#127-the-regraining)).

![Three crops of the old man's legs: Match Different Clip's output and the Pitié output, both dark
with a golden rope and nearly alike, and the 2013 truth, with a pink rope.](doc/tutorial/pitie.jpg)

*Frame 3850: Match Different Clip (left), Match Different Clip (Pitié) with its defaults (middle),
and the truth (right). Tears of Steel, (CC) Blender Foundation | mango.blender.org.*

On this pair, the figure shows that the two methods agree: their outputs differ by 2.6 code values
on average, and both are 15 to 16 code values from the truth, with the same golden rope. **Exact**
changes the Pitié output by only 1.2 code values on average here. The choice between the two
tasks is about the method and the time it takes, not a cure for content that the two shots don't
share.

## Exporting the grade

A stored grade can leave the node as a file, which OpenColorIO, the colour management library that
Natron uses, can apply in Natron or in another application. **Transform** chooses which grade is
written: with **3D LUT**, the table, as a `.csp` file or as a `.cube`; with **CDL**, the CDL, as an
ASC `.cc` file, or as `.ccc` or `.cdl`. The export controls are enabled only after an analysis, and
hidden in **Auto-analyze Per Frame**, whose grade is not stored.

1. Set **Transform** to the grade you want to export.
2. Type a path into **Export File**. Its extension chooses the format, and must match
   **Transform**: with **Transform** on **3D LUT**, a path ending in `.cc` writes nothing, and the
   **Status** field reads "With Transform set to 3D LUT, the Export File must end in .csp or
   .cube."
3. Press **Write**. The **Status** field then reads "Wrote" and the file's path.
4. To apply the file, create the node by hand: an OCIOFileTransform node, whose **File** is the
   exported file, with its **Interpolation** on **Linear**, the default; or, for a `.cc` or `.ccc`
   file, an OCIOCDLTransform node with **Read from file** checked and **File** set to the file. For
   a `.ccc`, **CCC Id** can stay empty, which takes the file's first correction, the only one that
   MatchGrade writes, or be the export file's base name, which MatchGrade writes as its id.
   Connect the node to the Source. On frame 3855 of walk-through 1, rendered in 32-bit float, the
   `.csp` applied by an OCIOFileTransform is at most 0.00008 from MatchGrade's own output, as the
   viewer shows it, and 0.000002 on average; the `.cc` and the `.ccc` applied by an
   OCIOCDLTransform, under Natron's default OpenColorIO configuration, are within 0.0000002 of
   MatchGrade's CDL output.

**Import File** and **Import** read a `.csp` back into the node as its stored grade: one that
MatchGrade wrote restores its analysis, and one from another tool loads as a table.

Three things are worth knowing
([export and import](MatchGrade.md#11-export-and-import)):

- The `.csp` is the closest export. It is exact for a grade analysed with the linear pre-LUT. For a
  grade analysed with the log pre-LUT, as in walk-throughs 1 and 2, OpenColorIO's reader smooths
  the file's per-channel shaper, which adds a small error: 0.0006 at the default 32 nodes per axis
  on the plug-in's test table, less than 0.0001 on frame 3855 above. MatchGrade's own **Import**
  reads the file exactly. A `.cube` has no per-channel shaper, so a grade analysed with the log
  pre-LUT is resampled onto evenly spaced nodes and loses precision in the dark values.
- Inside the node, colours beyond the Source's range are extrapolated along the grade's trend; an
  OpenColorIO reader clamps them to the range instead. If the shots you will grade with the file
  are brighter or darker than the reference frames, include such frames in the analysis.
- The `.cc` renders exactly as the node's CDL in an OCIOCDLTransform node under a version-1
  OpenColorIO configuration. Under a version-2 configuration, negative values are treated
  differently by the power, so pixels below 0 may differ.

## Tips and pitfalls

**Reference frames come first.** Nearly every poor match comes from reference frames that do not
cover the colours of the shot. Add frames before changing anything else, and remember that a
change of **Task**, of the reference frames, **Mask**, **Pre LUT**, **LUT Resolution**,
**Colourspace**, **Iterations**, of the alignment (**Scale**, **Translation**, **Crop Target**), or
of the Pitié task's analysis controls (all but **Apply**, **Regrain** and **Smoothness**) needs a
new analysis: the render keeps the stored grade until then, and the **Status** field says so. In
**Auto-analyze Per Frame**, **Pre LUT** and **LUT Resolution** act at once, since every rendered
frame is analysed
([inputs and parameters](MatchGrade.md#1-inputs-and-parameters)).

**Scene-linear plates want the log pre-LUT.** In **Match Graded Source** and **Match Different
Clip**, **Auto Detect** looks at the Source alone and chooses **Logarithmic** when its values are
spread more evenly on a log scale than on a linear one, as on the plate of walk-through 2; in
**Match Different Clip (Pitié)** it follows **Working Space** instead, Logarithmic with ACEScct and
Linear with Linear. **Pre LUT Used** shows the choice. When the shadows of a scene-linear plate
match poorly, set **Pre LUT** to **Logarithmic** yourself. Display-referred images, such as the
8-bit frames of walk-through 1, often do well with either; there, Auto Detect chose Logarithmic
too.

**Raise the LUT Resolution only when needed.** The default of 32 nodes per axis suits most grades.
Raise **LUT Resolution** (the slider goes to 64) when nearby colours are graded differently, for
example a skin tone and a similar background, and the result smooths them together; each step up
costs analysis time and needs more reference pixels per node, since a node with too few samples is
filled from its neighbours
([the threshold](MatchGrade.md#54-the-threshold)).

**Masks select what is matched.** Set **Mask** to **Alpha** to use only the pixels whose alpha is
above 0, or to **Inverted Alpha** for those whose alpha is 0 or below, the pixels that Alpha leaves
out; a partly transparent pixel is selected by Alpha, not by Inverted Alpha. The mask is binary: any
selected pixel gets the full grade, whatever its alpha. In **Match Graded Source** only the Source's
alpha is read; in the two **Match Different Clip** tasks, both clips' alphas are, which is how you
match the sky of one shot to the sky of the other when the two shots show different amounts of it.
With **Apply Grade to Masked Region** on, the default, only the selected pixels are graded; turn it
off to learn the grade from the selected region and apply it to the whole picture. The output alpha
is always the Source's
([the mask](MatchGrade.md#43-the-mask-the-alpha-and-non-finite-colours)).

**More iterations are not a better grade.** In **Match Different Clip**, the iterations match more
of the joint distribution of the channels, but they do not converge to the true grade: the count
only sets how much of that joint distribution is matched. Start with the default of 6 and change it
while comparing with a frame that was not used for the analysis
([the iterations](MatchGrade.md#66-what-the-iterations-converge-to)).
A CDL fitted to a **LAB** analysis can be poor; prefer the 3D LUT there.

**Choosing between the two Match Different Clip tasks.** Start with **Match Different Clip
(Pitié)** on its defaults when the analysis time doesn't matter: it moves the pixels themselves, on
finer histograms, and with **Apply** on **Exact** its result doesn't depend on **LUT Resolution**.
Use **Match Different Clip** when you want to try **YUV** or **LAB**, or for many quick
re-analyses. In the Pitié task, a **Relaxation** below 1 takes smaller steps along each direction,
for a gentler match, and **Random** rotations with a few different **Seed** values show how much of
the result depends on the directions chosen. **Exact** matters most on smooth gradients such as
skies, where the table's interpolation can show.

**Align before you analyse.** **Match Graded Source** refuses clips of different formats until
**Scale** or **Translation** is set, by **Align Target to Source** or by hand, and a Target that is
off by even a pixel or two blurs the grade near every edge. Check with **Show Aligned Target**
before the analysis. The alignment handles a scale per axis and a translation; a rotated or warped
Target must be corrected upstream, for example with a Transform node or a tracker, before it
reaches MatchGrade.

**Bad pixels are left out.** NaN and infinite pixels in either clip are skipped by the analysis; at
render time, a non-finite Source colour gives NaN in the 3D LUT output, so that it stays visible.

**Before any analysis, the node is transparent.** A node that has not been analysed, or whose
analysis failed, outputs the Source unchanged, alpha included
([before any analysis](MatchGrade.md#44-before-any-analysis)).

## Credits

The images of this tutorial are derived from *Tears of Steel*: Tears of Steel, (CC) Blender
Foundation | mango.blender.org, licensed under
[Creative Commons Attribution 3.0](https://creativecommons.org/licenses/by/3.0/). The figures are
crops of its frames, scaled, graded, transformed or matched with MatchGrade in Natron. The script
that makes them, [doc/tutorial_figures.py](doc/tutorial_figures.py), renders the tutorial's own
project with NatronRenderer, through
[doc/tutorial/render_panels.py](doc/tutorial/render_panels.py), and
[doc/tutorial/make_project.py](doc/tutorial/make_project.py) makes the project and its zip file,
with [doc/tutorial/download-footage.py](doc/tutorial/download-footage.py) in it; Natron's packaging
workflow runs it, and each Natron 2.6 release publishes the zip file.

## References

The entries are in the order of the authors' names; each ends with links to the sections that cite
it.

- Academy of Motion Picture Arts and Sciences, "ACEScct — A Quasi-Logarithmic Encoding of ACES
  Data for use within Color Grading Systems", S-2016-001, 2016,
  <https://docs.acescentral.com/encodings/acescct/>.
  [↩ Match Different Clip (Pitié)](#match-different-clip-pitié)
- F. Pitié, A. C. Kokaram and R. Dahyot, "N-Dimensional Probability Density Function Transfer and
  its Application to Colour Transfer", Tenth IEEE International Conference on Computer Vision
  (ICCV 2005), vol. 2, pp. 1434–1439, 2005.
  [doi:10.1109/ICCV.2005.166](https://doi.org/10.1109/ICCV.2005.166).
  [↩ Match Different Clip (Pitié)](#match-different-clip-pitié)
- F. Pitié, A. C. Kokaram and R. Dahyot, "Automated Colour Grading Using Colour Distribution
  Transfer", Computer Vision and Image Understanding 107(1–2), pp. 123–137, 2007.
  [doi:10.1016/j.cviu.2006.11.011](https://doi.org/10.1016/j.cviu.2006.11.011).
  [↩ Match Different Clip (Pitié)](#match-different-clip-pitié)
- F. Pitié, [frcs/colour-transfer](https://github.com/frcs/colour-transfer), the authors' MATLAB
  code, GPL-2.0, commit [50397f0](https://github.com/frcs/colour-transfer/tree/50397f0), the
  origin of the method. The plug-in's Pitié task is a clean-room implementation of the method,
  written from a specification of its behaviour; no code is derived from the MATLAB code. [↩ Match Different Clip (Pitié)](#match-different-clip-pitié)
- Xiph.org, the Tears of Steel footage, with its README and licence:
  [media.xiph.org/tearsofsteel](https://media.xiph.org/tearsofsteel/),
  [README.txt](https://media.xiph.org/tearsofsteel/tearsofsteel-footage-exr/README.txt).
  [↩ The footage and the project](#the-footage-and-the-project)
- [MatchGrade: the algorithm](MatchGrade.md),
  the method and every parameter of the plug-in. [↩ Introduction](#introduction)
