# ScreenKeyer: a tutorial on Tears of Steel plates

## TL;DR

Pick the screen colour from the plate, then look at the **Status** view instead of the image: it
shows black where the result is transparent, white where it is opaque and grey in between, so every
leftover of the screen and every hole in the foreground stands out. Raise **Screen Gain** a little
and set **Clip Black** and **Clip White** until the screen is black and the foreground white,
without hardening the hair; a small **Screen PreBlur** cleans the grain. The despill comes with the
key, so the result over a background has no green fringe. Foreground parts of the screen's own
colour need an inside mask; spots on the screen, a despot.

## Summary

This tutorial keys four green-screen shots of the open film *Tears of Steel* with ScreenKeyer,
openfx-misc's colour-difference keyer. The first shot, three actors in front of a large and fairly
even screen, is keyed step by step: picking the **Screen Colour**, reading the **Status** view,
choosing the **Screen Balance** and the **Screen Gain**, clipping the matte with **Clip Black** and
**Clip White** (and **Clip Rollback** for the edges that a hard clip removes), smoothing the grain
with **Screen PreBlur**, growing or shrinking the matte, checking the despill and the **Screen
Replace** colours, and putting the result over a background. Each step shows its effect on the plate
in a figure.

The three other shots each bring one problem: a screen that is lit unevenly, where **Screen Gain**
works and the **Shadow Gain** of the tuning group backfires; tracking markers on the screen, which
**Screen Despot White** removes, and a green curtain that belongs to the screen, which also serves
for an exercise on keeping a green object with an inside mask; and a hand in motion blur over a
green screen, next to objects that pick up green spill. A short troubleshooting section lists the
usual symptoms and the parameter that fixes each.

## Introduction

A *green screen* (or blue screen) is a backdrop of one saturated colour, placed behind the actors so
that it can be replaced by another image later. *Keying* computes, for each pixel, a *matte* (or
alpha): 0 where the pixel shows only the screen, 1 where it shows only the foreground, and a
fraction where it shows both, as at the edges of hair or in motion blur. The keyed foreground is
then *composited* over a background. Keying also needs a *despill*: light from the screen colours
the foreground's edges and shiny surfaces (the *spill*), and that colour must go, or the foreground
keeps a green fringe over the new background.

ScreenKeyer measures, in each pixel, how much more of the screen's main channel (green here) it has
than of the two others, and compares that difference with the screen colour's own: the ratio is the
amount of screen in the pixel. The same amount gives the matte and the despill, which subtracts that
much screen colour. The method and every parameter are described in [ScreenKeyer: the
algorithm](ScreenKeyer.md); this tutorial shows how to use them, and links to the sections of that
document for the details.

The tutorial has five parts. [The plates](#the-plates) says where to get the footage and how the
figures were made, and [Assets](#assets-the-natron-project-and-the-plates) how to open the
tutorial's Natron project next to it. [A walk-through](#a-walk-through-on-shot-02_3c) keys the first
shot from the default settings to the composite. [Particular problems](#particular-problems) treats
the three other shots. [Troubleshooting](#troubleshooting) closes with a list of symptoms and fixes.
The steps work in any OpenFX host; where a host matters, Natron is the example.

This diagram shows the order of the walk-through, and which view each step is judged in.

```mermaid
flowchart LR
    pick[Pick the Screen Colour] --> status[Status view]
    status --> gain[Balance and Gain]
    gain --> clip[Clip Black and Clip White]
    clip --> pre[Screen PreBlur]
    pre --> grow[Dilate, Softness, Despot]
    grow --> spill[Despill and Replace]
    spill --> comp[Composite over Bg]
```

Each box is a subsection of the walk-through, judged in the view that it names (the Status view
unless the text says otherwise).

## The plates

*Tears of Steel* is a short film made by the Blender Foundation in 2012, whose footage is published
under the [Creative Commons Attribution 3.0 licence](https://creativecommons.org/licenses/by/3.0/)
(see the [footage's README](https://media.xiph.org/tearsofsteel/README.txt)). Every figure of this
tutorial is derived from it: Tears of Steel, (CC) Blender Foundation | mango.blender.org.

The tutorial uses frame 00010 of the shots 02_3a, 02_3c, 04_2a and 04_5a, as linear half-float
OpenEXR images of 1920 by 1012 pixels. Each frame can be downloaded from
`https://media.xiph.org/tearsofsteel/tearsofsteel-footage-exr/<shot>/linear_hd/<shot>_<frame>.exr`,
for example
[02_3c_00010.exr](https://media.xiph.org/tearsofsteel/tearsofsteel-footage-exr/02_3c/linear_hd/02_3c_00010.exr).
Read them with the host's image reader in a linear colour space, so that ScreenKeyer sees the values
as they were recorded.

The figures were rendered without a user interface, by ScreenKeyer in openfx's hostDemo test host at
full resolution, then cropped, scaled, encoded in sRGB as a viewer shows them, and saved as JPEG
(photographs and composites) or PNG (mattes and Status views), by the script
[doc/tutorial_figures.py](doc/tutorial_figures.py), which gives every parameter value used. In the
figures with several panels, the panels are separated by a grey gap, and are described from left to
right.

## Assets: the Natron project and the plates

The node graphs of this tutorial make a Natron project, `screenkeyer-tutorial.ntp`, in the binary
project format of Natron 2.6, which Natron 2.6.0 and later versions open. It has one backdrop per
section of the tutorial: the walk-through on 02_3c and the three particular problems. Each backdrop
holds a Read node for its plate and a ScreenKeyer node with the settings that its section ends with,
connected to a shared background. A Python script, `download-footage.py`, downloads the four plates
from Xiph.org, checks them, and puts them where the project reads them. Both come in
`screenkeyer-tutorial.zip`, which Natron makes and publishes with each Natron 2.6 release, at
<https://github.com/NatronGitHub/Natron/releases/download/tutorials-2.6/screenkeyer-tutorial.zip>,
with its SHA-256 checksum in `screenkeyer-tutorial.zip.sha256` next to it. Natron's weekly builds
publish it too, as `Natron-RB-2.6-tutorials-screenkeyer-tutorial.zip` on the
[testing release](https://github.com/NatronGitHub/Natron/releases/tag/natron_testing): rename that
one `screenkeyer-tutorial.zip` for the commands below. Unzip the file, then run the script in the
folder that it made, with Python 3.8 or later. The Python of the python.org installer for macOS
first needs its `Install Certificates.command`, in its folder of the Applications folder, run once;
without it, the downloads fail with `CERTIFICATE_VERIFY_FAILED`. Then:

```bash
unzip screenkeyer-tutorial.zip -d screenkeyer-tutorial
cd screenkeyer-tutorial
python3 download-footage.py
```

In the Windows Command Prompt, the same with the `tar` command that Windows 10 and later include
(or Explorer's Extract All, to unzip the file into a `screenkeyer-tutorial` folder), and with `py`,
the Python launcher of the python.org installer (or `python`, with the Microsoft Store's Python):

```bat
mkdir screenkeyer-tutorial
tar -xf screenkeyer-tutorial.zip -C screenkeyer-tutorial
cd screenkeyer-tutorial
py download-footage.py
```

The plates are not part of the project. They come from the Tears of Steel footage site, under the
licence and with the attribution given in [The plates](#the-plates). These are the four files, all
of frame 00010:

- [02_3a_00010.exr](https://media.xiph.org/tearsofsteel/tearsofsteel-footage-exr/02_3a/linear_hd/02_3a_00010.exr)
- [02_3c_00010.exr](https://media.xiph.org/tearsofsteel/tearsofsteel-footage-exr/02_3c/linear_hd/02_3c_00010.exr)
- [04_2a_00010.exr](https://media.xiph.org/tearsofsteel/tearsofsteel-footage-exr/04_2a/linear_hd/04_2a_00010.exr)
- [04_5a_00010.exr](https://media.xiph.org/tearsofsteel/tearsofsteel-footage-exr/04_5a/linear_hd/04_5a_00010.exr)

The project reads every file through Natron's `[Project]` variable, the folder of the `.ntp` file,
and holds no absolute path, so it opens wherever it is put, as long as the plates sit in a `footage`
folder next to it, one folder per shot:

```text
screenkeyer-tutorial.ntp
footage/02_3a/02_3a_00010.exr
footage/02_3c/02_3c_00010.exr
footage/04_2a/04_2a_00010.exr
footage/04_5a/04_5a_00010.exr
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
mkdir screenkeyer-tutorial
cd screenkeyer-tutorial
"<NatronRenderer>" -t "<openfx-misc>/ScreenKeyer/doc/tutorial/make_project.py" </dev/null
python3 download-footage.py
```

`make_project.py` needs no network access. It writes `screenkeyer-tutorial.ntp`, a copy of
[doc/tutorial/download-footage.py](doc/tutorial/download-footage.py), the empty `footage` folders
and `screenkeyer-tutorial.zip`, which holds the other three, in the current folder. On Windows, the
commands above also run in Git Bash, with the paths written with `/` (such as `"C:/Program
Files/Natron/bin/NatronRenderer.exe"`) and with `py` instead of `python3` for the Python of
python.org. In the Command Prompt, which has no `/dev/null`, the last two lines are (with `python`
instead of `py` for the Microsoft Store's Python)

```bat
"<NatronRenderer>" -t "<openfx-misc>\ScreenKeyer\doc\tutorial\make_project.py" <NUL
py download-footage.py
```

The background of the composites, a dusk gradient from a warm orange at the bottom to a deep blue at
the top, is a Ramp node of the project, *Background (dusk gradient)*, so it needs no file. The
figures used the same gradient, made by OpenImageIO's `oiiotool`:

```bash
oiiotool --pattern fill:top=0.05,0.09,0.22:bottom=0.55,0.30,0.16 1920x1012 3 -d float -o bg.exr
```

The 04_2a backdrop holds the inside-mask exercise of its section: a Roto node, *Curtain (inside
mask, exercise)*, whose shape covers the curtain, and which ScreenKeyer reads through the alpha of
its InM input. For the shot's own result, where the curtain goes with the screen, set InM Component
to None, and clear the curtain's faint trace with an outside mask, as its section shows.

## A walk-through on shot 02_3c

Shot 02_3c shows three actors in white and purple suits in front of a large green screen, with lab
equipment and two dark monitors in the foreground. The man in the middle has curly hair, and the
woman on the right long dreadlocks: fine detail that the matte must keep.

![Shot 02_3c: three actors seen from the back and the front, in front of a green screen, with a desk
lamp, lab equipment and two dark monitors in the foreground.](doc/tutorial/02_3c-plate.jpg)

*The plate of shot 02_3c, frame 00010. Tears of Steel, (CC) Blender Foundation | mango.blender.org.*

Connect the plate to ScreenKeyer's **Source** input. The node has three other inputs, all optional:
**InM**, the inside mask; **OutM**, the outside mask (a garbage matte); and **Bg**, the background
that the **Composite** view puts the result over. Connect the new background to Bg now, so that the
composite can be checked at any step.

### Pick the screen colour

The **Screen Colour** is black by default, and a black or grey screen colour keys nothing: until it
is set, the output is the source, opaque. Sample the screen into the parameter with the host's
colour picker. In Natron, click the **Screen Colour** swatch to turn the picker on. Then, in a
Viewer, Ctrl+Shift-drag (Cmd+Shift on macOS) a rectangle over an area of the screen that is typical
of it, neither its brightest spot nor a shadow: the parameter gets the average over the rectangle.
Ctrl-click (Cmd-click) picks a single pixel instead. Click the swatch again, or click in the Viewer
without a modifier, to turn the picker off. Natron's pickers give linear values by default
(Preferences > User Interface > Linear color pickers), which is what the key needs; the steps are in
[Natron's guide to the colour
pickers](https://natron.readthedocs.io/en/rb-2.6/guide/getstarted-environment-color.html#picking-a-color-in-the-viewer).
Here a patch above the actors' heads gives about (0.027, 0.25, 0.056) in linear values; the largest
channel, green, becomes the *primary* channel of the key.

Setting the colour also sets **Screen Balance**: to 0.95 for a blue screen, to 0.5 otherwise, as
here. Once the balance has been changed by hand, a new screen colour leaves it alone ([section
1.1](ScreenKeyer.md#11-balance-weights-and-saturation)).

### Read the Status view

The keyed image over a background hides most defects: a matte of 0.95 instead of 1 is invisible on a
bright suit, but it lets 5 % of the background through. Switch **View** to **Status**. It shows
black where the result is fully transparent, white where it is fully opaque and grey everywhere
else, so that any value that is not 0 or 1 (to within $2^{-15}$) stands out. It also tints in green
the pixels whose matte the screen matte processing (the clips, the Clip Rollback, the pre-blur, the
despots, the dilate and the softness) raised, in blue those that the inside mask made more opaque,
and in dark red those that the outside mask or the source alpha made more transparent ([section
6](ScreenKeyer.md#6-views)).

![The Status view after picking the screen colour: the screen is grey with a black patch at the top
centre, the actors and the equipment are mostly white, and the monitors and the desk at the bottom
are white with grey speckles.](doc/tutorial/02_3c-status-picked.png)

*The Status view with only the Screen Colour set. Tears of Steel, (CC) Blender Foundation |
mango.blender.org.*

Two problems show. The screen is black only at the top centre, where it is at least as bright as the
picked colour: elsewhere it is a little darker, so its pixels hold less screen than the picked
colour and keep a matte of 0.1 to 0.2. And the dark monitors and the desk are speckled with grey:
they are so dark that the noise of the camera, which has some green in it, makes them a little
transparent. The rest of the walk-through fixes both.

### Balance the screen

**Screen Balance** chooses what the primary channel is compared with: at 0, with the smaller of the
two other channels of the screen colour (red here); at 1, with the larger one (blue here); at 0.5,
with their mean. The screen itself keys at any balance, since a pixel of the screen colour has the
same difference as the picked colour; what changes is how the foreground colours that contain some
green are keyed. The figure shows the **Screen Matte** view of the equipment and the purple suit.

![Three panels of the lower left of the plate: the lamp, a pale green control panel and the purple
suit; the screen matte at a balance of 0, almost all white but for the panel's labels; the screen
matte at a balance of 1, where the control panel and the equipment are
grey.](doc/tutorial/02_3c-balance.jpg)

*Left to right: the plate; the Screen Matte at a Screen Balance of 0; at 1. Tears of Steel, (CC)
Blender Foundation | mango.blender.org.*

At a balance of 1, the pale green control panel and the grey equipment are compared with their blue
channel, which is low, so their green stands out and they become partly transparent. At 0 they are
compared with their red, and they stay nearly opaque: only the light-green labels of the control
panel go grey, against the whole panel and the equipment at 1. Keep the default 0.5 unless a
foreground colour needs one side. On this screen, whose red is its smallest other channel, a blue
object stays more opaque near 1, where it is compared with its own blue, and a yellow one near 0,
where it is compared with its red.

### Raise the gain, then clip the matte

**Screen Gain** makes the key stronger: above 1, the ratio of the pixel's difference to the screen
colour's is scaled up, and a pixel that holds a fraction $t$ of the screen colour gets a key of
$g^2 t$ ([section 1.2](ScreenKeyer.md#12-gain)). A gain of 1.1 makes a screen pixel 85 % as bright
as the picked colour transparent, which clears most of the screen. A large gain also eats into the
edges and into the foreground colours that contain green, so raise it only until the screen is
nearly clean.

**Clip Black** and **Clip White** then stretch the matte: values at or below Clip Black become 0,
values at or above Clip White become 1, and the values in between are spread over $[0, 1]$ ([section
3](ScreenKeyer.md#3-screen-matte-processing)). They act on the matte only, after the key.

![Two Status views: with a Screen Gain of 1.1, the screen is mostly black but noisy in its lower
part and the desk is speckled; with Clip Black 0.1 and Clip White 0.85 added, the screen is black
except for a few speckles at its bottom and the foreground is
white.](doc/tutorial/02_3c-gain-clip.png)

*The Status view with a Screen Gain of 1.1 (left), then with Clip Black 0.1 and Clip White 0.85
(right). Tears of Steel, (CC) Blender Foundation | mango.blender.org.*

With Clip Black at 0.1 and Clip White at 0.85, the screen turns black and the speckles of the desk
and the monitors white. The faint green tint on the equipment and the control panel left of centre
is the Status view saying that Clip White raised the matte there. Set Clip White no lower than
needed: every value above it becomes 1, and a semi-transparent edge pushed to 1 becomes opaque: the
background no longer shows through it, and it shows its despilled colour plus what Screen Replace
adds back.

Clip values far apart from 0 and 1 harden the edges. The next figure shows the man's hair in the
**Screen Matte** view: with the clips above (left), the curls keep their soft grey edges; with Clip
Black 0.3 and Clip White 0.6 (middle), the edges turn hard and the thin curls disappear. **Clip
Rollback** restores the edges that the clip removed, within its distance in pixels of the clipped
matte ([section 3.2](ScreenKeyer.md#32-rollback)): at 3 pixels (right), the grey edges come back
around a core that the clip made solid.

![The screen matte of the curly hair, three times: soft edges with mild clips; hard edges and
missing curls with Clip Black 0.3 and Clip White 0.6; soft edges again with a Clip Rollback of
3.](doc/tutorial/02_3c-hair-clip.png)

*The Screen Matte of the hair with mild clips (left), hard clips (middle), and hard clips with a
Clip Rollback of 3 (right). Tears of Steel, (CC) Blender Foundation | mango.blender.org.*

### Smooth the grain with a pre-blur

The speckles that remain at the bottom of the screen are camera noise: a few pixels where the noise
lowered the green are less "screen" than their neighbours. **Screen PreBlur** blurs the image that
the matte is computed from, by its size in pixels, and leaves the colour alone: the despill still
uses the unblurred plate ([section 8](ScreenKeyer.md#8-pre-blur)).

![Two Status views of the screen above the lamp and the equipment: with speckles of grey in the
screen at the left, then with most of them gone after a pre-blur of 1.5 pixels, and a grey band left
at the bottom right.](doc/tutorial/02_3c-preblur.png)

*The Status view of the screen above the equipment, without a pre-blur (left) and with a Screen
PreBlur of 1.5 (right). Tears of Steel, (CC) Blender Foundation | mango.blender.org.*

A pre-blur of 1.5 pixels removes most of the speckles. The grey band that stays at the bottom right
is the darkest part of the screen, which an outside mask clears (see [Compose over a
background](#compose-over-a-background)). Keep the pre-blur small: it also softens the matte of fine
detail, since the hair is blurred into the screen before the key. Near the borders of the image, the
pre-blur mixes in black from outside the image, which can raise the matte of a thin line of pixels
along the border.

### Grow, shrink and soften the matte

Three more operations shape the matte, each in pixels at full resolution ([section
3](ScreenKeyer.md#3-screen-matte-processing)). **Screen Dilate** grows the opaque area (positive
values) or shrinks it (negative values), with sub-pixel precision; **Screen Softness** blurs the
matte; **Screen Despot Black** and **Screen Despot White** remove small spots, holes in the opaque
areas and specks in the transparent ones. The figure shows the first two on the hair.

![The screen matte of the hair, three times: shrunk by 1.5 pixels, with fewer curls; as keyed;
softened by 3 pixels, with blurred edges.](doc/tutorial/02_3c-dilate.png)

*The Screen Matte of the hair with a Screen Dilate of −1.5 (left), as keyed (middle), and with a
Screen Softness of 3 (right). Tears of Steel, (CC) Blender Foundation | mango.blender.org.*

Shrinking removes a thin rim of screen colour around a solid object, at the cost of fine detail;
softening hides a jagged edge, at the cost of sharpness. This shot needs neither, and the
walk-through leaves them at 0.

### Check the despill and the replace colours

The despill is part of the key: wherever the key finds an amount of screen in a pixel, it subtracts
that much screen colour from it ([section 1.4](ScreenKeyer.md#14-despill-and-matte)). The result is
a premultiplied colour, and the **Final Result** view outputs it with the matte as alpha. The
**Intermediate Result** view, which puts the matte on the source colour without the despill, shows
what the despill does.

![Two composites of the man's head over a dusk gradient: without the despill, the hair has a green
fringe; with the despill, the edges of the hair are brown and blend into the
background.](doc/tutorial/02_3c-despill.jpg)

*The hair over the background without the despill (the Intermediate Result composited, left) and
with it (the Composite view, right). Tears of Steel, (CC) Blender Foundation | mango.blender.org.*

When the matte processing raises the matte, for example a Clip White, a pre-blur or a positive
Screen Dilate, the despilled colour of those pixels is too dark for their new opacity: the key took
out the screen colour, and the processing made the pixel more opaque without putting anything back.
**Screen Replace** chooses what goes back ([section 4](ScreenKeyer.md#4-replace-colours)): **None**
adds nothing; **Source** adds back the spill that the despill removed, in proportion; **Hard
Colour** adds the **Screen Replace Colour**; **Soft Colour**, the default, adds that colour with the
brightness of the removed spill. Where the processing lowers the matte, the colour is scaled down
with it, except with None, which leaves the colour as it is.

![Two composites of the hair with the matte grown by 1.5 pixels: with Screen Replace None, the hair
has dark outlines; with Soft Colour, the outlines are a neutral grey that blends in, both at twice
their size.](doc/tutorial/02_3c-replace.jpg)

*A few curls at twice their size, with a Screen Dilate of 1.5 and Screen Replace None (left) or Soft
Colour (right). Tears of Steel, (CC) Blender Foundation | mango.blender.org.*

### Compose over a background

With the settings so far (Screen Colour (0.027, 0.25, 0.056), Screen Gain 1.1, Clip Black 0.1, Clip
White 0.85, Screen PreBlur 1.5), the **Composite** view puts the result over the Bg input. In a
larger graph, use the Final Result view and a separate merge node instead: the Final Result is
premultiplied, which is what an "over" merge expects. Turn on **Unpremultiply Result** only for a
tool downstream that needs a straight colour.

![The final composite: the three actors and the equipment over a dusk gradient, without green around
the hair or the suits.](doc/tutorial/02_3c-composite.jpg)

*The final composite of shot 02_3c. Tears of Steel, (CC) Blender Foundation | mango.blender.org.*

The suits and the hair hold up. The darkest parts of the screen, just above the equipment at the
right, remain a little opaque; an outside mask, a garbage shape drawn around them and connected to
OutM, would clear them without a stronger clip. **OutM Component** is None by default, so a
connected mask has no effect until it is set (Alpha for a roto shape).

## Particular problems

### An uneven screen: shot 02_3a

Shot 02_3a shows a dark control board in front of a green screen that is brighter on the left than
on the right, and darker still in the lower right corner. With the screen colour picked on its upper
right part, (0.128, 0.245, 0.080), the Status view (left panel of the figure) shows the screen grey
almost everywhere, with black only in its brightest pixels: one colour cannot stand for a screen
that varies that much.

There are two ways to key more of the dark screen, and the figure shows why the first is the right
one here. **Screen Gain** at 1.3 (middle) clears most of the screen (a strip at the top left stays
grey), and the board stays white. **Shadow Gain**, in the **Tuning** group, at 1.5 (right) also
clears most of the screen, but turns the board grey. The tuning gains scale the primary channel of
the pixel, by a curve of its level ([section 2](ScreenKeyer.md#2-tuning)), so they add a key to
every dark pixel that has some green, grey ones included, whereas Screen Gain scales the colour
difference, which a neutral pixel does not have.

![Three Status views of shot 02_3a: with the screen colour picked, the right part of the screen is
grey; with a Screen Gain of 1.3, it is mostly black and the board white; with a Shadow Gain of 1.5,
the screen is mostly black but the board is grey.](doc/tutorial/02_3a-uneven.png)

*Shot 02_3a in the Status view: as picked (left), with a Screen Gain of 1.3 (middle), with a Shadow
Gain of 1.5 (right). Tears of Steel, (CC) Blender Foundation | mango.blender.org.*

Keep the tuning gains for foregrounds whose own colour needs them: a dark green costume that keys
too much can be held with a Shadow Gain below 1, a bright one with a Highlights Gain below 1, with
**Mid Tones At** choosing the level that the **Midtones Gain** acts on.

### Tracking markers and a green curtain: shot 04_2a

Shot 04_2a looks through a window frame onto a deep green screen. Small orange dots, tracking
markers for the camera, are taped to the screen, and a pale green curtain hangs inside the window.
With its screen colour picked, (0.0071, 0.1824, 0.0139), and Clip Black 0.1 and Clip White 0.9, the
screen matte (middle panel) is black except for the markers, which are opaque spots, and the
curtain, which is partly transparent.

**Screen Despot White** removes the white spots up to its size from the transparent areas of the
matte, by an erosion followed by a dilation: at 20 pixels (right panel), the markers are gone, and
the edges of the window and the lamp keep their shape. **Screen Despot Black** does the reverse for
holes in the opaque areas.

![Three panels of the window of shot 04_2a: the plate, with orange markers on the green screen and a
green curtain at the bottom left; the screen matte with white dots for the markers and a grey
curtain; the screen matte after a Screen Despot White of 20, without the
dots.](doc/tutorial/04_2a-markers.jpg)

*Shot 04_2a: the plate (left), the Screen Matte (middle), and the Screen Matte with a Screen Despot
White of 20 (right). Tears of Steel, (CC) Blender Foundation | mango.blender.org.*

The green curtain belongs to the screen: the production keys it out with the rest, and the
background that replaces the screen replaces it too. The plain key is therefore the right start for
this shot, but it leaves the curtain only mostly transparent: about a quarter opaque on average, the
faint grey trace in the left panel below. A higher **Clip Black** thins the trace without clearing
it: at 0.3, half of the curtain is still a little opaque, while the semi-transparent edges elsewhere
in the frame have already lost some of their opacity. An *outside mask* clears it: a shape drawn
over the whole curtain, up to the window frame without crossing it, connected to OutM, with **OutM
Component** set (Alpha for a roto shape), makes the result there fully transparent.

As an exercise, suppose that the curtain had to stay, as if it were a green prop of the foreground.
It has the screen's colour, so the key sees it as screen, and no setting of the key can tell its
pixels from the screen's. An *inside mask*, a shape drawn around the curtain (with the host's roto
tool, for example a Roto node in Natron) and connected to InM, forces the result there to be opaque.
**InM Component** is None by default, so a connected mask has no effect until it is set: Alpha for a
roto shape (the figure's mask, a grey image, uses Luminance). Draw the shape close to the object, a
little inside its edge: any screen inside it becomes opaque, in the replace colour.

![Four panels of the curtain: the composite without a mask, where the curtain is faint and
transparent; the Status view with the inside mask, where the curtain is blue; the composite with the
mask and Inside Replace Soft Colour, where the curtain is grey; with Inside Replace Source, where it
is green.](doc/tutorial/04_2a-curtain.jpg)

*The curtain of shot 04_2a, left to right: composited without a mask; the Status view with the
inside mask; composited with Inside Replace Soft Colour; with Inside Replace Source. Tears of Steel,
(CC) Blender Foundation | mango.blender.org.*

In the exercise, the mask makes the curtain opaque, as the blue of the Status view shows, but its
colour is still the despilled one, from which the key removed the green. **Inside Replace** chooses
what goes back where the inside mask raises the matte, with the same methods as Screen Replace
([section 5](ScreenKeyer.md#5-masks-and-source-alpha)). Its default, Soft Colour, puts back a grey
of the right brightness; **Source** puts back the removed colour itself, so the curtain is green
again. Use Source for a foreground object that really has the screen's colour, and Soft Colour for
one that is only lit by it.

### Motion blur and spill: shot 04_5a

In shot 04_5a, a hand moves fast across a green screen above a desk of electronic equipment, and the
camera blurs it. The screen here is a less saturated, yellowish green, (0.149, 0.274, 0.0875), and
the shot is grainy, so it is keyed with Clip Black 0.15, Clip White 0.9 and a Screen PreBlur of 1.5.

![Three panels of the moving hand: the plate, blurred by the motion, over the green screen; its
screen matte, with a soft transition where the hand crosses the screen; the composite over the dusk
gradient.](doc/tutorial/04_5a-motion.jpg)

*The hand of shot 04_5a: the plate (left), the Screen Matte (middle) and the composite (right).
Tears of Steel, (CC) Blender Foundation | mango.blender.org.*

Motion blur is a mix of foreground and screen, as a semi-transparent edge is, and the colour
difference keys it in proportion. Keep the clips mild on such shots: a Clip Black or Clip White that
is too strong turns the blur into a hard edge, which the eye notices at once on a moving object.

The desk shows the other side of the despill. A dark beer bottle and the grey surfaces around it
pick up green light from the screen, on their rims and their highlights. The despill removes it
wherever the key finds some screen, whether or not the pixel is part of the matte's edge.

![Two composites of the bottle and the desk: without the despill, the bottle's rim and the grey
surfaces have a green tint; with it, they are neutral.](doc/tutorial/04_5a-spill.jpg)

*The bottle and the desk without the despill (left) and with it (right). Tears of Steel, (CC)
Blender Foundation | mango.blender.org.*

Where some spill is left around the foreground, the **Despill Bias** changes the despill without
changing the matte: turn off **Use Alpha Bias for Despill**, then pick into Despill Bias, with the
same picker, a colour of the foreground, such as a skin tone or a hair colour. The pixel and the
screen colour are divided by that colour, channel by channel, before the despill's key, so its hue
changes the weights of the channels ([section 1.3](ScreenKeyer.md#13-biases)). **Alpha Bias** acts
on the matte and, while Use Alpha Bias for Despill is on, on the despill too: pick into it, with the
same picker, a colour of the foreground that the key makes too transparent, when the screen colour
is not a pure primary.

## Troubleshooting

The most frequent symptoms, and what to try first:

| Symptom | What to try |
|---|---|
| The output is the source, opaque, with nothing keyed | Set the Screen Colour: a black or grey one keys nothing. |
| The screen is grey in the Status view | Pick a darker part of the screen, raise Screen Gain a little, then Clip Black. |
| The foreground is speckled with grey | Lower Clip White a little below 1, or use Screen Despot Black for holes. |
| The screen is speckled with grain | A small Screen PreBlur (1 or 2 pixels), then Clip Black. |
| The hair edges are hard or the thin strands are gone | Clips closer to 0 and 1, or a Clip Rollback of a few pixels. |
| A dark or grey foreground turns transparent | Lower the Shadow Gain, or the Screen Gain; check the Screen Balance. |
| A foreground part of the screen's own colour disappears | An inside mask on InM, with InM Component set, and Inside Replace Source. |
| Markers or rigging remain on the screen | Screen Despot White, or an outside mask on OutM, with OutM Component set. |
| A green fringe remains around the foreground | Check the Final Result or Composite view (the Intermediate Result has no despill); then the Despill Bias. |
| Dark outlines appear where the matte was grown or clipped | Screen Replace Soft Colour or Source instead of None. |
| A thin opaque line along the image border | A smaller Screen PreBlur, or an outside mask along the border. |
| The matte is too hard at the edges | Screen Softness, or milder clips. |
| The matte is too soft, or a rim of screen surrounds the foreground | Clip Black and Clip White a little closer together, or a negative Screen Dilate. |

The spatial sizes (Screen PreBlur, Clip Rollback, the despots, Screen Dilate and Screen Softness)
are in pixels at full resolution, whatever the proxy scale of the viewer, so a setting chosen at
half resolution renders the same at full resolution. Very large sizes are slow on large images
([section 10](ScreenKeyer.md#10-known-limitations)), and a Screen Dilate, a despot or a Clip
Rollback of about a thousand pixels or more, unless it covers the whole image, is refused with an
error message ([section 3.1](ScreenKeyer.md#31-the-grow-operator)). Every parameter, with its
default and its range, is listed in the [appendix of the
algorithm](ScreenKeyer.md#appendix-the-parameters).

## References

- Tears of Steel, a short film by the Blender Foundation, 2012:
  [mango.blender.org](https://mango.blender.org/).
- The README of the Tears of Steel footage, with its licence:
  [media.xiph.org/tearsofsteel/README.txt](https://media.xiph.org/tearsofsteel/README.txt).
- The Creative Commons Attribution 3.0 licence:
  [creativecommons.org/licenses/by/3.0](https://creativecommons.org/licenses/by/3.0/).
- Natron's guide, picking a colour in the Viewer:
  [natron.readthedocs.io](https://natron.readthedocs.io/en/rb-2.6/guide/getstarted-environment-color.html#picking-a-color-in-the-viewer).
- [ScreenKeyer: the algorithm](ScreenKeyer.md), the method and every parameter of the plug-in.
