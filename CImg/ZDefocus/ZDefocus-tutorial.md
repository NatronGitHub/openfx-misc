# ZDefocusCImg and DefocusCImg: a tutorial

## TL;DR

ZDefocusCImg gives an image a shallow depth of field from a depth map. Connect the image to the
**Source** input and the depth to the **Depth** input, tell the node what the depth holds (**Depth
Channel** and **Math**), pick the value in focus with **Focal Plane Setup** or **Use Focus Point**,
and set the blur at infinity with **Size**, capped by **Maximum Size**. Keep **Fill Foreground** on
so that a blurred foreground becomes transparent at its edges, turn **Blur Inside** off when a
sharp edge stands against a very bright background, and choose the bokeh with **Filter Type**.
DefocusCImg blurs the whole image by one radius; it suits a flat background, not a scene with depth.

## Summary

A real lens focused at some distance blurs everything nearer or farther than that distance, and
the blur grows with the distance from the focus. In compositing, this blur is usually added after
the render or the shoot, from a depth map: one value per pixel that says how far the pixel is.
ZDefocusCImg computes a blur radius for every pixel from its depth with the thin-lens formula,
blurs the image in depth layers of equal blur, and merges them from far to near, so that a
blurred foreground covers what lies behind it, as it does through a lens.

This tutorial works on single frames of the Spring dataset, an open benchmark rendered from the
Blender Studio film *Spring*, whose depth is exact, and on synthetic images that show each effect
on its own. On them, the two ways of reading the depth, as a disparity or as a distance, give the
same blur, within 0.00002 on average. A blurred foreground spreads over the in-focus pixels behind
it as far as its own radius and no farther, and with **Blur Inside** off, the in-focus pixels next
to a blurred background change by less than 0.01. The same depth edge gives a halo of 0.016 when
the depth and the image edges match, and five times as much when the depth edge is eroded by two
pixels. Three hand-made layers blurred with DefocusCImg darken the background around an in-focus
object to half its value, where ZDefocusCImg does not.

## Introduction

The tutorial assumes that you can build a node graph in Natron, read images and use the viewer,
but nothing about depth of field. Terms are defined where they first appear. The behaviour of each
control is specified in [ZDefocusCImg: the algorithm](ZDefocus.md), which this tutorial links to
when you want the details; its [parameter table](ZDefocus.md#11-the-parameters) lists every control
with its default.

The first section presents the plates (the images and their depth maps) and the Natron project
that holds the tutorial's node graphs. The next six sections follow the order in which you set
up a defocus: connecting the image and the depth, choosing the focal plane, choosing the amount of
blur, checking the occlusion at depth edges, which is where layered defocus succeeds or fails,
choosing the shape of the bokeh, the image of an out-of-focus point, and masking the effect. A
section on the depth layers explains the one quality control that trades speed for smoothness,
and the next one shows what DefocusCImg, the blur without depth, can and cannot do. The advanced
topics at the end cover the limits of depth maps at edges, disparity versus depth, a rack focus, a
custom bokeh, and proxy renders. The project holds the nodes of the sections, in backdrops named
after them.

The diagram shows the graph that every section starts from: two Read nodes, one for the image and
one for its depth, feed a ZDefocusCImg node, which the viewer shows.

```mermaid
flowchart LR
  I["Read: shot_image.exr"] -->|Source| Z["ZDefocusCImg"]
  D["Read: shot_depth.exr"] -->|Depth| Z
  Z --> V["Viewer"]
```

## The plates and the project

The plates are eight single frames, each one an image and its depth map, in linear OpenEXR files.
Four come from Spring, at 1920 × 1080: a creature in focus with a girl and grass in front of it and
mountains behind (`sp_0038_0101_creature`), a girl in focus under a rib arch with a rock and a
bright sky behind her (`sp_0021_0103_ribs`), a close-up of the girl in front of a rock
(`sp_0005_0001_rackfocus`), and a rock between plants and trees (`sp_0044_0015_forest`). Spring is
published under the [Creative Commons Attribution 4.0 licence](https://creativecommons.org/licenses/by/4.0/)
([Mehl et al. 2023](#ref-mehl2023)). Four come from Hypersim, a dataset of indoor scenes, at
1024 × 768: glass lamps (`hs_054_001_lamps`), slats in front of stools (`hs_055_003_slats`), a
library with a table, a bookshelf and windows (`hs_027_009_library`), and bamboo leaves in front of
a curtain (`hs_010_009_bamboo`). Hypersim is published under the
[Creative Commons Attribution-ShareAlike 3.0 licence](https://creativecommons.org/licenses/by-sa/3.0/)
([Roberts et al. 2021](#ref-roberts2021)), and its frames are used only in the project, not in this
page's figures.

Each shot has two files in `footage/<shot>/`: `<shot>_image.exr`, the image in linear RGB, and
`<shot>_depth.exr`, the depth. The depth file has the *inverse depth* in its R channel, 0 at
infinity: for Spring, the stereo disparity in pixels, the shift of a point between the two views
of a stereo camera, which is proportional to the inverse of its distance; for Hypersim, 1/z with
z in metres. Its G channel has the planar depth z in metres, 0 at infinity too, and B is 0.

The plates come in one file, `zdefocus-plates-v1.zip` (46 MB), with `zdefocus-credits-v1.txt`,
which gives the source, the authors, the licence and the changes made for every file, on the
[tutorial-assets release of openfx-misc](https://github.com/NatronGitHub/openfx-misc/releases/tag/tutorial-assets).
The node graphs are in a Natron project, `zdefocus-tutorial.ntp`, saved by Natron 2.6, which opens
it. A Python script, `download-footage.py`, downloads the plates and the credits, checks their
SHA-256 checksums, and unzips the plates where the project reads them. The project and the script
come in `zdefocus-tutorial.zip`, which Natron makes and publishes with each Natron 2.6 release, at
<https://github.com/NatronGitHub/Natron/releases/download/tutorials-2.6/zdefocus-tutorial.zip>,
with its SHA-256 checksum in `zdefocus-tutorial.zip.sha256` next to it. Natron's weekly builds
publish it too, as `Natron-RB-2.6-tutorials-zdefocus-tutorial.zip` on the
[testing release](https://github.com/NatronGitHub/Natron/releases/tag/natron_testing). Unzip the
file, then run the script in the folder that it made, with Python 3.8 or later.
The Python of the python.org installer for macOS first needs its
`Install Certificates.command`, in its folder of the Applications folder, run once; without it, the
downloads fail with `CERTIFICATE_VERIFY_FAILED`. Then:

```bash
unzip zdefocus-tutorial.zip -d zdefocus-tutorial
cd zdefocus-tutorial
python3 download-footage.py
```

In the Windows Command Prompt, the same with the `tar` command that Windows 10 and later include
(or Explorer's Extract All, to unzip the file into a `zdefocus-tutorial` folder), and with `py`,
the Python launcher of the python.org installer (or `python`, with the Microsoft Store's Python):

```bat
mkdir zdefocus-tutorial
tar -xf zdefocus-tutorial.zip -C zdefocus-tutorial
cd zdefocus-tutorial
py download-footage.py
```

Until Natron 2.6.0 is out, or if you prefer, make the project yourself with the script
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
mkdir zdefocus-tutorial
cd zdefocus-tutorial
"<NatronRenderer>" -t "<openfx-misc>/CImg/ZDefocus/doc/tutorial/make_project.py" </dev/null
python3 "<openfx-misc>/CImg/ZDefocus/doc/tutorial/download-footage.py"
```

`make_project.py` needs no network access: it writes `zdefocus-tutorial.ntp`, the empty `footage`
folder and the zip file in the current folder. On Windows, the commands above also run in Git Bash,
with the paths written with `/` (such as `"C:/Program Files/Natron/bin/NatronRenderer.exe"`) and
with `py` instead of `python3` for the Python of python.org. In the Command Prompt, which has no
`/dev/null`, the last two lines are (with `python` instead of `py` for the Microsoft Store's Python)

```bat
"<NatronRenderer>" -t "<openfx-misc>\CImg\ZDefocus\doc\tutorial\make_project.py" <NUL
py "<openfx-misc>\CImg\ZDefocus\doc\tutorial\download-footage.py"
```

The project reads every file through Natron's `[Project]` variable, the folder of the `.ntp` file,
and holds no absolute path, so it opens wherever it is put, as long as the plates sit in the
`footage` folder next to it:

```text
zdefocus-tutorial.ntp
footage/sp_0038_0101_creature/sp_0038_0101_creature_image.exr, ..._depth.exr
...
footage/hs_010_009_bamboo/hs_010_009_bamboo_image.exr, ..._depth.exr
```

The Read nodes are at the top of the project, the images in one row (`ReadCreature`, `ReadRibs`,
`ReadRackfocus`, `ReadForest`, `ReadLamps`, `ReadSlats`, `ReadLibrary`, `ReadBamboo`) and their
depths in the row below (`ReadDepthCreature` and so on). They read the files as they are, in
scene-linear values, with no colour conversion: a depth must never go through a colour transform.
Each section's backdrop holds its ZDefocusCImg nodes with the settings that the section uses;
connect a viewer to see them. The project's format is HD, 1920 × 1080, the size of the Spring
shots; the Hypersim shots, smaller, show at the bottom left of the frame. The steps below build the
same graphs from scratch, if you prefer.

![The creature frame of Spring: a girl in a red coat walks through tall grass in front of a large
furry creature on long legs, with mountains and a pale sky behind; next to it, its disparity in
grey, white for the near grass and the girl, mid-grey for the creature, black for the sky and the
mountains.](doc/tutorial/plates.png)

*The creature frame (left) and its disparity, the R channel of its depth file (right), shown from
0 (black) to 25 pixels (white). Spring dataset (Mehl et al. 2023), CC BY 4.0; Spring, (CC) Blender
Foundation | Blender Studio.*

The figure shows what a depth map looks like. Near objects have a large disparity and look white,
the creature at a disparity of 6 is grey, and 64 % of the pixels, the sky and the distant
mountains, have a disparity of 0, which the plug-in reads as infinity.

## Connecting the image and the depth

ZDefocusCImg has four inputs: **Source**, the image to blur; **Depth**, the depth map; **Filter**,
an optional image of the bokeh; and **Mask**, which limits the effect. The depth has an input of
its own, so an image and a depth stored in separate files need no node to combine them. The Depth
input may be any image of the same size as the Source; the node reads one channel of it, **Depth
Channel** (R by default), and **Math** says what that channel holds
([from depth to blur radius](ZDefocus.md#5-from-depth-to-blur-radius)). The **R**, **G**, **B**
and **A** checkboxes choose the channels of the Source that are blurred; the others pass through.
The depth map should not be antialiased: at an antialiased edge, the edge pixels get a depth
between the two objects and seem to float between them (see
[depth edges and their limits](#depth-edges-and-their-limits)).

1. **Connect the inputs.** Press Tab in the node graph, type ZDefocusCImg and create the node (it
   is also in the Filter menu). Connect `ReadCreature` to its **Source** input and
   `ReadDepthCreature` to its **Depth** input.
2. **Read the disparity.** Leave **Depth Channel** on **R** and **Math** on **Far = 0**, the
   defaults: the value is an inverse depth, 0 at infinity, which is what a disparity is. Set
   **Focus Plane (C)** to 6.016, the disparity of the creature, **Size** to 15 and **Maximum Size**
   to 40. This is the project's `ZDefocusDisparity` node.
3. **Or read the depth.** Set **Depth Channel** to **G** and **Math** to **Depth**: the value is a
   distance, larger for farther pixels. The creature is then at 34.92 m, the distance that its
   disparity gives with the dataset's camera, so set **Focus Plane (C)** to 34.92. This is the
   project's `ZDefocusDepth` node.

The two nodes give the same image: on the creature frame, they differ by 0.00002 on average, and
by at most 0.11 on a few pixels where the half-float depth file rounds the distance. With **Far =
0**, the blur of a pixel of inverse depth $d$, focused at $d_f$, is

```math
b = \mathrm{Size}\left(\frac{d}{d_f} - 1\right),
```

and with **Depth** it is $`\mathrm{Size}\,(z_f/z - 1)`$, the same number, since $d$ is proportional
to $1/z$. In both cases **Size** is the blur radius at infinity, in pixels of the full-resolution
image, whatever the focus: here the sky is blurred by 15 pixels. A pixel in front of the focus has
a positive blur, which grows quickly as it nears the camera, and **Maximum Size** caps it: the
girl, at a disparity of 21.9, is blurred by 39.6 pixels, just under the cap, and the grass nearer to
the camera reaches it ([the thin-lens model](ZDefocus.md#1-the-thin-lens-model)).

The other options of **Math** cover the other kinds of maps: **Far = 1** for a normalized depth
buffer, 0 at the near plane and 1 at the far plane, which is at infinity; **Direct** for a map
that already holds the blur, which is then **Size** times $\lvert Z - C\rvert$, with $Z$ the depth
value and $C$ the **Focus Plane (C)**; and the negated variants (**-Depth**, **Far = -0**, **Far =
-1**, **-Direct**) for maps whose sign is the opposite. **-Direct** gives the same blur as
**Direct** with the layers in the reverse order: the larger values are nearer.

## Choosing and showing the focal plane

The *focal plane* is the set of points that the lens renders sharp, here the pixels whose depth
value equals **Focus Plane (C)**. Four controls help to choose it and its surroundings.

1. **Show it.** Set **Output** to **Focal Plane Setup**. The node then shows, instead of the
   defocused image, the blur of every pixel in false colour: red for the pixels in front of the
   focal plane and blue for those behind it, brighter for a larger blur (the blur divided by
   **Size**), and green for those in focus, over the Source at half intensity (**Show Image**).
   With a **Depth of Field** of 0, only the pixels exactly at the focus are green. This is the
   project's `ZDefocusFocalPlane` node ([the setup outputs](ZDefocus.md#10-the-setup-outputs)).
2. **Pick it on the image.** Turn **Use Focus Point** on: the viewer then shows the **Focal Point**,
   a point that you drag onto the object to keep sharp, and the node reads the focus from the depth
   under it at each render, instead of **Focus Plane (C)**. The project's `ZDefocusFocusPoint` node
   has its point on the creature's body, where the disparity is 6.0. Since the depth is read at
   render time, an animated point follows a moving object; on a depth edge or on a noisy depth map,
   the value it reads can jump, so place it inside a surface
   ([the render setup](ZDefocus.md#3-the-render-setup)).
3. **Widen it.** **Depth of Field** makes a range of depths sharp around the focus instead of a
   single value. It is a dead zone in the relative defocus $d/d_f - 1$: at 0.2, the pixels within
   10 % of the focus on either side, here the disparities from 5.41 to 6.62, are sharp, and the
   blur starts from 0 at the ends of the range, so it stays continuous. Focal Plane Setup shows the
   widened range in green.
4. **Soften the focus.** **Blur Inside**, on by default, gives the pixels that the defocus does not
   blur a very small blur of their own, half a pixel, so that the transition from the sharp to the
   blurred pixels is smooth ([Blur Inside](ZDefocus.md#86-blur-inside-and-the-unblurred-pixels)).

![Left, the creature frame in false colour: the girl and the near grass in red, the sky and the
mountains in blue, the creature in its own colours with almost no tint; right, the defocused
frame, with the creature sharp, the girl and the grass strongly blurred and the mountains softly
blurred.](doc/tutorial/focal-plane.png)

*Focal Plane Setup (left) and the Result (right), focused on the creature at a disparity of 6.016,
Size 15, Maximum Size 40. Spring dataset (Mehl et al. 2023), CC BY 4.0; Spring, (CC) Blender
Foundation | Blender Studio.*

In the figure, the creature has almost no tint, since its blur is near 0; the girl and the grass,
in front of it, are red, and the mountains and the sky behind it are blue. The Result matches the
colours: the creature is sharp, the girl and the grass are blurred by up to 40 pixels, and the sky
by 15.

## Size and Maximum Size

**Size** sets how strong the defocus is: the blur radius of the objects at infinity, in pixels of
the full-resolution image, the same whatever the focus. It plays the part of the lens aperture: a
larger Size is a wider aperture and a shallower depth of field. **Maximum Size** caps the blur of
every pixel, which matters for the pixels close to the camera, whose blur would otherwise grow
without bound; it also sets how far around each output pixel the node reads the Source, so a
larger Maximum Size costs more render time: keep it as low as the nearest objects allow
([the render setup](ZDefocus.md#3-the-render-setup)).

The project uses Size 15 and Maximum Size 40 on the 1920-pixel Spring frames, and Size 10 and
Maximum Size 25 on the 1024-pixel Hypersim frames. Start with a Size that gives the background the
softness you want, then raise Maximum Size until the nearest objects stop looking flat, if the
render time allows.

**Output** on **Layer Setup** shows the same false colours as Focal Plane Setup after the blur has
been rounded to the depth layers, the steps in which the node actually blurs. The section on
[layers](#layers) explains them; with the defaults, the steps are fine enough to leave alone.

## Occlusion

At a depth edge, two objects at different depths meet in the image, and the nearer one hides part
of the farther one. A lens blurs both, each by its own amount, and the result depends on which one
is nearer. ZDefocusCImg handles the two cases differently, and they are where a depth-based
defocus is most often judged.

### A blurred foreground over the focus

When the foreground is blurred, it spreads over its neighbours and becomes semi-transparent near
its edges, so that what lies behind it shows through. A single image does not hold what the
foreground hides, so the node estimates it: with **Fill Foreground** on, the default, it fills the
hidden part of the background from the farther pixels around it before it merges the blurred
foreground over it ([filling the hidden background](ZDefocus.md#85-filling-the-hidden-background-and-the-merge)).

1. Look at the project's `ZDefocusDisparity` node on the girl, in front of the creature's leg.
2. Turn **Fill Foreground** off (the project's `ZDefocusNoFill` node) and compare.

![Three crops of the girl in front of a leg of the creature: sharp in the source; blurred with
Fill Foreground on, fading softly into the leg; blurred with Fill Foreground off, with a harder
edge against the leg.](doc/tutorial/near-fill.png)

*The girl of the creature frame: the Source (left), the Result with Fill Foreground on (middle) and
off (right). Spring dataset (Mehl et al. 2023), CC BY 4.0; Spring, (CC) Blender Foundation |
Blender Studio.*

With Fill Foreground off, the blurred girl keeps a hard inner edge where she meets the leg: inside
her silhouette, nothing of the background is known, so the blur there has only her own colours.
With it on, she fades out on both sides of her silhouette. The two renders differ by up to 0.58
near the girl, and not at all on the in-focus pixels: the fill changes only what the blurred
foreground covers. The project's `ZDefocusSlats` node shows the same case indoors, slats in front
of in-focus stools. The filled background is an estimate, and it may show smeared detail that the
scene does not have; if a blurred foreground shows such smears where a hard inner edge would look
better, turn Fill Foreground off.

### An in-focus object over a blurred background

When the background is blurred and the object in front of it is sharp, the object must stay sharp,
and the background must not spill over it: a lens would not let the background's light reach the
object's pixels. In ZDefocusCImg the background is blurred in its own layers, and its blur is
divided by its own coverage, so its colours stay behind the object and no dark halo forms around
it ([intensity leakage](ZDefocus.md#162-intensity-leakage-and-halos-at-depth-edges)).

![Two crops of the girl of the ribs frame, in front of a dark rock under the rib arch: in the
source the rock is sharp; in the result the rock is blurred and the girl's hair and face stay
sharp.](doc/tutorial/far-behind.png)

*The girl of the ribs frame, focused at a disparity of 37.03: the Source (left) and the Result
(right). Spring dataset (Mehl et al. 2023), CC BY 4.0; Spring, (CC) Blender Foundation | Blender
Studio.*

In the figure, the rock behind the girl is blurred, and her hair keeps its detail against it. The
project's `ZDefocusRibs` node is this render. With **Blur Inside** off, the in-focus pixels within
3 pixels of the blurred rock change by at most 0.0085: nothing of the background reaches them. The
project's `ZDefocusLibrary` node shows the same case indoors, a bookshelf in front of bright
windows, with **Blur Inside** off for the reason given in the
[advanced topics](#depth-edges-and-their-limits).

### Both at once, on a synthetic scene

A synthetic scene shows the two cases on their own, with no texture to hide them: a grey checkered
square in focus, over a striped background blurred by 7.5 pixels, with a red bar in front of the
square's right edge, blurred by 20 pixels. Its depth is exact, with the same edges as the image.

![Top: the synthetic scene, a grey checkered square on a blue striped background with a red
vertical bar at its right edge; its Focal Plane Setup, the square green, the background blue, the
bar red; and the Result, the background and the bar blurred, the square sharp. Bottom: the
blurred bar below the square, magnified, with Fill Foreground on, fading on both sides, and off,
with flat red over a wider band.](doc/tutorial/synthetic.png)

*Top: the synthetic scene, its Focal Plane Setup and the Result (Size 10, Maximum Size 25, focus
1). Bottom: the blurred bar, magnified four times, with Fill Foreground on (left) and off (right).
Synthetic images drawn by doc/tutorial_figures.py.*

The blurred bar spreads into the square: its red adds 0.31 to the square's pixels 4 pixels from
the bar, 0.21 at 8, 0.11 at 12 and 0.04 at 16, and nothing beyond 18 pixels, within its 20-pixel
radius, as a lens would do. Elsewhere, the square is untouched: with **Blur Inside** off, it is
identical to the input; with **Blur Inside** on, the default, its pixels are softened by a blur of
half a pixel, which changes them by 0.016 on average on this fine checker, so that nothing is
sharper than the focus ([Blur Inside](ZDefocus.md#86-blur-inside-and-the-unblurred-pixels)). The
bottom row shows **Fill Foreground** on the bar alone: it changes the render by up to 0.27, at the
bar's edges.

## Filter shapes

The bokeh, the image of an out-of-focus point, takes the shape of the lens aperture. **Filter
Type** chooses it ([the apertures](ZDefocus.md#83-the-apertures)):

- **Disc**, the default: a round aperture. **Filter Shape** blends it with a Gaussian, a soft blur
  with no edge: 1 is the disc, 0 the Gaussian.
- **Bladed**: the polygonal iris of a real lens, with **Blades**, **Roundness** (how much the sides
  bulge), **Rotation**, an inner polygon (**Inner Size**, **Inner Feather**, **Inner Brightness**)
  and the central hole of a mirror lens (**Catadioptric**). **Blades** is the number of sides, 5 by
  default: 3 gives a triangle, 6 a hexagon. **Roundness** 0 gives straight sides and 1 a circle.
  **Rotation** turns the polygon counter-clockwise, in degrees. **Inner Size** and **Inner
  Feather** are fractions of the polygon: the light inside the bokeh is **Inner Brightness** (0
  black, 1 as bright as the edge) up to the smaller of the two, the edge's beyond the larger, and
  rises linearly in between, so the feather goes outwards from Inner Size when Inner Feather is
  above it, and inwards when below. **Catadioptric** cuts a round hole of **Catadioptric
  Size** in the middle, for the ring-shaped bokeh of a mirror lens.
- **Image**: the kernel given by the Filter input (see [a custom bokeh](#a-custom-bokeh)).

**Aspect Ratio** is the width over the height of the Disc and Bladed kernels: below 1 they are
narrower, above 1 shorter, like the oval bokeh of an anamorphic lens. **Output** on **Filter
Shape Setup** shows the kernel itself, at a radius of 127.5 pixels.

![Four kernels on black: a white disc, a soft Gaussian spot, a five-sided polygon with curved
sides and a dimmer inside, and a narrower seven-sided oval.](doc/tutorial/filter-shapes.png)

*Filter Shape Setup of the Disc, of the Gaussian (Filter Shape 0), of the Bladed filter with its
defaults (5 blades), and of the Bladed filter with 7 blades, Roundness 0.5 and Aspect Ratio 0.6.
Synthetic images drawn by doc/tutorial_figures.py.*

The shape shows only on small, bright highlights: a large surface blurred by a disc or a polygon
looks about the same. On a display-referred image, whose highlights were clipped near 1, even the
highlights stay dull once blurred. Two controls brighten them before the blur
([Gamma Correction and Bloom](ZDefocus.md#7-gamma-correction-and-bloom)):

- **Gamma Correction** raises the values between 0 and 1 to the power 2.2 before the blur and
  undoes it after. On a display-referred image, this blurs in linear light, as a lens does. A
  scene-linear plate, such as these, already is linear: there, Gamma Correction is a look, which
  weights the blur towards the brighter values and so brightens the bokeh of the highlights.
- **Bloom** multiplies the out-of-focus pixels brighter than **Bloom Threshold** by up to **Bloom
  Gain**, more for the more blurred pixels, so that their bokeh stand out.

![Three crops of the bright tips of the creature's stalks against the sky: sharp in the source;
blurred into soft spots; blurred into brighter spots with Gamma Correction and
Bloom.](doc/tutorial/highlights.png)

*The stalk tips of the creature frame, with the focus on the girl (disparity 21.9): the Source
(left), the Disc (middle), and the Disc with Gamma Correction and Bloom, Bloom Threshold 0.3 and
Bloom Gain 4 (right). Spring dataset (Mehl et al. 2023), CC BY 4.0; Spring, (CC) Blender
Foundation | Blender Studio.*

On the brightest stalk tips, the mean value is 0.55 with the Disc. Gamma Correction alone raises
it to 0.59, Bloom alone to 1.05, and the two together to 0.75, less than Bloom alone, since Bloom
then boosts the gamma-raised values, which are smaller below 1, and the boost is partly undone
with the gamma after the blur. The figure uses both, for blurred tips that stand out against the
sky without burning out. This is the project's
`ZDefocusHighlights` node. The project's `ZDefocusLamps` node puts a six-bladed iris on the
glass lamps of the Hypersim lamps shot, whose reflections are true highlights.

## Masking the effect

The Mask input limits the defocus to a part of the image. Connect an image whose alpha is 1 where
the defocus applies and 0 where the Source must stay as it is: the output is the defocused image
where the mask is 1, the Source where it is 0, and a mix of the two in between. **Invert Mask**
applies the defocus where the mask is 0 instead, and **Fringe** only at the soft edge of the mask.
**Mix** blends the whole output with the Source: 1 is the full effect, 0 the Source
([the output](ZDefocus.md#9-the-output)). A mask mixes two finished images; it does not change
which pixels occlude which, so use the depth, not the mask, to keep an object sharp.

## Layers

The node does not blur every pixel by its own radius: that would be slow, and colours would leak
across depth edges. It rounds the blur radii to a set of *kernel levels*, groups the pixels of each
level into a layer, blurs each layer with one kernel, and merges the layers from far to near
([kernel levels and slices](ZDefocus.md#6-kernel-levels-and-slices)). The levels are what
**Output** on **Layer Setup** shows.

- **Automatic Layer Spacing**, on by default, sets the levels from Maximum Size alone: twice
  Maximum Size levels on each side of the focus, at most 50, finer near the focus, where the eye
  sees the steps best. At Maximum Size 40, that is 50 levels on each side.
- Without it, **Depth Layers** (50 by default, at most 256) sets the number of levels on each
  side, and **Layer Curve** their spacing: 1, the default, is the spacing of the automatic mode,
  finer near the focus; 0 spaces them evenly in radius; −1 makes them finer near Maximum Size.
  More layers render more slowly.

![Top: two Layer Setup views of the ribs frame in red and blue, the left one smooth, the right one
in a few flat steps. Bottom: crops of the rib arch, the left one with a gradual blur, the right one
blurred more strongly and uniformly.](doc/tutorial/layers.png)

*Layer Setup (top) and a crop of the Result on the rib arch (bottom), with the automatic spacing
(left) and with 3 layers at Layer Curve 0 (right), focus 37.03, Size 15, Maximum Size 40. Spring
dataset (Mehl et al. 2023), CC BY 4.0; Spring, (CC) Blender Foundation | Blender Studio.*

With three layers, the steps are 11.3 pixels of radius apart, and every pixel whose blur is below
11.3 pixels gets the same 5.65-pixel kernel: the ribs nearest to the focus are blurred more than
they should be, and so is the girl, in focus: with so few layers, even the first level is blurred,
and the in-focus pixels change by 0.019 on average, against 0.004 with the automatic spacing. A
surface that recedes in depth also changes its blur in visible steps, the *banding* of layered
methods ([banding](ZDefocus.md#161-discretization-banding-between-slices)).
The project's `ZDefocusThreeLayers` and `ZDefocusLayerSetup` nodes are these settings. Few layers
render faster; keep the automatic spacing unless the render time matters more than the banding.

## DefocusCImg in short

DefocusCImg is the lens blur without depth: it blurs the whole image by one radius, **Defocus**,
with the same kinds of aperture as ZDefocusCImg (Disc, Bladed and Image, under **Filter Type**,
with **Filter Shape**), but its own disc, whose rows end with a partially covered pixel, and its own
**Aspect Ratio**, which keeps the height at Defocus and widens the kernel above 1, where
ZDefocusCImg's shortens it
([DefocusCImg](ZDefocus.md#87-defocuscimg-the-span-disc-the-row-step-and-full-precision)). It is
the right tool for an element that is flat or far away, such as a background plate behind a
foreground that is composited later.

A scene with depth can be split by hand into layers, each blurred by DefocusCImg with its own
radius and merged back from far to near. The project's "DefocusCImg in short" backdrop does this on
the library shot, in three layers of the inverse depth: the far windows and walls, the bookshelf in
focus, and the near table.

```mermaid
flowchart LR
  D["ReadDepthLibrary"] --> KF["Keyer: far"]
  D --> KM["Keyer: focus"]
  D --> KN["Keyer: near"]
  I["ReadLibrary"] -->|A| MF["Merge in: far"]
  I -->|A| MM["Merge in: focus"]
  I -->|A| MN["Merge in: near"]
  KF -->|B| MF
  KM -->|B| MM
  KN -->|B| MN
  MF --> DF["DefocusCImg: 5"]
  MN --> DN["DefocusCImg: 9"]
  MM -->|A| OF["Merge over"]
  DF -->|B| OF
  DN -->|A| ON["Merge over"]
  OF -->|B| ON
```

1. **Key each layer.** A Keyer node on the depth, with **Keyer Mode** on **Color** and **Key
   Color** red (1, 0, 0), keys the R channel: its alpha is 1 between **Center** + **Tolerance
   (lower)** and **Center** + **Tolerance (upper)**, and 0 elsewhere with both softnesses at 0.
   Set Keyer Mode, then Key Color, first: editing Key Color in the panel sets Center, both
   tolerances and both softnesses from the colour (for red, Center 0, the tolerances 0,
   **Softness (lower)** -1 and **Softness (upper)** 1). Then set the other values. The project's `KeyFar`, `KeyFocus` and `KeyNear` nodes
   key the inverse depths up to 0.125, from 0.125 to 0.2105, and from 0.2105 to 1, with both
   softnesses at 0 and these values:

   | Node | Center | Tolerance (lower) | Tolerance (upper) |
   |---|---|---|---|
   | `KeyFar` | 0.0625 | -0.0625 | 0.0625 |
   | `KeyFocus` | 0.16775 | -0.04275 | 0.04275 |
   | `KeyNear` | 0.60525 | -0.39475 | 0.39475 |
2. **Cut the image.** A Merge node with **Operation** on **in**, the image on its A input and a key
   on its B input, keeps the image where the key is 1 (`MatteFar`, `MatteFocus`, `MatteNear`).
3. **Blur the out-of-focus layers.** A DefocusCImg node on the far layer and one on the near layer,
   with the blur of ZDefocusCImg at their typical depth: 5 pixels for the far layer and 9 for the
   near one (`DefocusFar`, `DefocusNear`).
4. **Merge from far to near.** A Merge node on **over** puts the focus layer over the blurred far
   layer (`OverFocus`), and another puts the blurred near layer over that (`OverNear`).

![Top: the synthetic scene defocused in three layers with DefocusCImg, and with ZDefocusCImg; the
two look alike. Bottom: the top left corner of the square, magnified: a dark shadow surrounds the
square in the layered version, and none in the ZDefocusCImg version.](doc/tutorial/layered-defocus.png)

*The synthetic scene blurred in three layers with DefocusCImg and merged (left), and with
ZDefocusCImg (right); below, the top left corner of the square, magnified five times. Synthetic
images drawn by doc/tutorial_figures.py.*

The figure shows where the layered approach breaks. The far layer has a hole where the square was
cut out, and DefocusCImg blurs the hole into the background around it, which turns dark: just
outside the square, the background falls to 0.17, against 0.35 away from it, where ZDefocusCImg
keeps it at 0.31. The layers also have hard edges and a single blur each, so a surface that spans
several depths, such as the library's floor, gets one blur for all of them; and the blurred near
layer has nothing behind it at its edges. In the project's library graph, the merged alpha falls
below 1 along the edges of the blurred layers, where black shows through. ZDefocusCImg avoids each
of these: it divides each layer's blur by its coverage, fills the hidden background, and uses as
many layers as the blur needs.

## Advanced topics

### Depth edges and their limits

Each pixel has a single depth, and every depth-based defocus depends on how well the depth edges
match the image edges ([depth-map aliasing](ZDefocus.md#163-depth-map-aliasing-and-depthcolor-misalignment)).
The synthetic scene, without the bar, shows four depth edges at the left edge of the square: one
that matches the image edge, one antialiased (the edge pixels get a depth halfway between the two
sides), one dilated by 2 pixels (the square's depth reaches 2 pixels into the background), and one
eroded by 2 pixels (the background's depth reaches 2 pixels into the square). **Blur Inside** is
off.

![Four magnified crops of the left edge of the checkered square over the blurred background: a
clean edge; a lighter outline along the edge; a sharp band of background along the edge; a wider
light halo.](doc/tutorial/depth-edges.png)

*The left edge of the square, magnified seven times, with a matched, an antialiased, a dilated and
an eroded depth edge (left to right). Synthetic images drawn by doc/tutorial_figures.py.*

Just outside the square, over 15 pixels, the background differs from the background blurred alone
by at most 0.016 with the matched edge, 0.044 with the antialiased one, and 0.082 with the eroded
one, where the square's own edge pixels are blurred with the background and leave a light halo.
The dilated edge gives 0.027, but leaves a 2-pixel ring of the background unblurred around the
square. A depth map that is not antialiased and is aligned with the image works best; when a depth
map is estimated, from stereo or from a single image, its edges are often a few pixels off, and a
small erosion or dilation of the depth, chosen by eye on the edges that matter, is the usual fix.
The project's `ZDefocusBamboo` node shows a limit of the fill: thin leaves blurred in front of an
in-focus curtain hide a background that the fill must estimate from the curtain around them, so
the leaves can leave smooth, leaf-shaped patches on it.

**Blur Inside on an HDR silhouette.** With Blur Inside on, the default, the pixels that the defocus
does not blur are softened by a 3 × 3 blur of half a pixel, so that they are never sharper than
the focus. Next to a very bright background, this blur brings some of the background's light into
the object's edge pixels. On a synthetic dark square (0.07) over a background whose mean is 2.8,
the square's edge column goes from 0.07 to 0.23 with Blur Inside on, a one-pixel glow, and stays at
0.07 with it off; the next column is unchanged in both cases. Turn **Blur Inside** off for an
in-focus object against a bright sky or a window, as the project's `ZDefocusLibrary` node does
([Blur Inside](ZDefocus.md#86-blur-inside-and-the-unblurred-pixels)).

![Three magnified crops of the edge of a dark checkered square against a very bright cyan and white
background: the source; Blur Inside on, with a thin bright line on the square's edge; Blur Inside
off, with no line.](doc/tutorial/hdr-edge.png)

*The edge of a dark square over a bright background, magnified seven times: the Source (left), Blur
Inside on (middle) and off (right). Synthetic images drawn by doc/tutorial_figures.py.*

### Disparity versus depth

The two ways of the second section give the same blur, but inverse depth is the more natural input.
Its infinity is 0, a finite number, where a distance would be infinite, and the blur is linear in
it: the blur of a pixel is Size times its distance from the focus in inverse depth, relative to the
focus. A depth map that was filtered or antialiased in inverse depth therefore gives the blur of
the average, not the average of two very different blurs. With **Depth**, a value of 0 or less is
also at infinity, as the sky of these plates is in both channels.

A stereo disparity relative to a convergence plane, or the inverse depth that monocular depth
estimators give, has an unknown offset, and $d/d_f - 1$ is wrong for it. **-Direct** gives a blur of
**Size** times $\lvert d - d_f\rvert$, which is right whatever the offset; **Size** is then the
blur per unit of disparity ([from depth to blur radius](ZDefocus.md#5-from-depth-to-blur-radius)).

### A rack focus

A *rack focus* moves the focus from one object to another during a shot. Animate **Focus Plane
(C)**: the project's `ZDefocusRackFocus` node, on the close-up of the girl, has a keyframe at
frame 1 on the rock behind her (disparity 14.64) and one at frame 48 on her face (95). Every Read
node holds its single frame over the project's range, so play frames 1 to 48 or render them.
**Use Focus Point** with an animated **Focal Point** does the same by following a point of the
image.

![Two frames of the close-up: the girl blurred in front of a sharp rock, then the girl sharp in
front of a blurred rock.](doc/tutorial/rack-focus.png)

*The rack focus at frame 1, focused on the rock (left), and at frame 48, focused on the girl
(right). Spring dataset (Mehl et al. 2023), CC BY 4.0; Spring, (CC) Blender Foundation | Blender
Studio.*

### A custom bokeh

With **Filter Type** on **Image**, the kernel is the Filter input, within its region of definition
and centred on its centre, read from **Filter Channel** (A by default; **Use Input Channels** takes
one kernel per channel). The project's `ZDefocusImageFilter` node uses a 64-pixel square from a
Rectangle node, turned by 45 degrees in a Transform node (`FilterRectangle`, `FilterTurn`), for a
diamond-shaped bokeh on the lamps. If the Filter input is not connected, or its Filter Channel is 0
everywhere, as the alpha of an RGB image is, the Disc is used. A coloured Filter with **Use Input
Channels** on gives each channel its own kernel, for a coloured bokeh such as the fringes of
chromatic aberration. **Image Filter** chooses how the Filter is resized to the blur radius (Cubic
by default); the filters with negative lobes can make the bokeh ring, and **Clamp Image Filter**
removes that. Large kernels are computed with a
fast Fourier transform, which is slower than the Disc
([the apertures](ZDefocus.md#83-the-apertures)).

The Source and the output of ZDefocusCImg must have the same channels, and Natron gives the output
the channels of the input that has the most: with an RGBA Filter, read the Source as RGBA too, as
the project's `ReadLamps` does (**Output Components** on **RGBA**), or the render stops with "The
Source and Output images have different numbers of components."

### Proxy renders

Draft renders and renders at a reduced scale (the proxy mode of the viewer) always use the
Gaussian, the cheapest aperture: the shape of the bokeh, and the Gamma Correction and Bloom
highlights that depend on it, show only at full scale. All the radii scale with the render, so a
proxy shows the right amount of blur, and the depth layers are those of the full-resolution
radii. The Focal Point is read from the depth at the render's own scale, so on a depth edge a proxy
may focus on another depth than the full render ([edge cases](ZDefocus.md#12-edge-cases)).

## Credits

The Spring frames of the plates and of the figures are from the Spring dataset
([Mehl et al. 2023](#ref-mehl2023)),
licensed under [Creative Commons Attribution 4.0](https://creativecommons.org/licenses/by/4.0/),
rendered from the assets of the open movie *Spring*, (CC) Blender Foundation | Blender Studio. The
Hypersim frames of the plates are from the Hypersim dataset
([Roberts et al. 2021](#ref-roberts2021)), Apple Inc.,
licensed under [Creative Commons Attribution-ShareAlike 3.0](https://creativecommons.org/licenses/by-sa/3.0/);
the plates made from them keep that licence, and they appear only in the project. The figures are
crops of the Spring frames, scaled, and renders of ZDefocusCImg and DefocusCImg on them and on
synthetic images. The script that makes them, [doc/tutorial_figures.py](doc/tutorial_figures.py),
renders them with hostDemo, openfx's command-line OpenFX host, and prints the numbers that this
tutorial quotes. [doc/tutorial/make_project.py](doc/tutorial/make_project.py) makes the project and
its zip file, with [doc/tutorial/download-footage.py](doc/tutorial/download-footage.py) in it;
Natron's packaging workflow runs it for each release and each weekly build, and publishes the zip
file.

## References

The entries are in the order of the authors' names; each ends with links to the sections that cite
it.

- <a id="ref-mehl2023"></a>L. Mehl, J. Schmalfuss, A. Jahedi, Y. Nalivayko and A. Bruhn, "Spring: A High-Resolution
  High-Detail Dataset and Benchmark for Scene Flow, Optical Flow and Stereo", IEEE/CVF Conference
  on Computer Vision and Pattern Recognition (CVPR 2023), 2023, <https://spring-benchmark.org/>;
  the data: [doi:10.18419/darus-3376](https://doi.org/10.18419/darus-3376); the film:
  [Spring, Blender Studio](https://studio.blender.org/films/spring/).
  [↩ The plates and the project](#the-plates-and-the-project), [↩ Credits](#credits)
- <a id="ref-roberts2021"></a>M. Roberts, J. Ramapuram, A. Ranjan, A. Kumar, M. A. Bautista, N. Paczan, R. Webb and J. M.
  Susskind, "Hypersim: A Photorealistic Synthetic Dataset for Holistic Indoor Scene
  Understanding", IEEE/CVF International Conference on Computer Vision (ICCV 2021), 2021,
  <https://github.com/apple/ml-hypersim>. [↩ The plates and the project](#the-plates-and-the-project),
  [↩ Credits](#credits)
- [ZDefocusCImg: the algorithm](ZDefocus.md), the method and every parameter of the plug-in.
  [↩ Introduction](#introduction)
