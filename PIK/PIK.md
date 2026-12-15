# PIK and PIKColor: a colour-difference keyer and its clean plate

## TL;DR

PIK pulls a key from a blue or green screen by comparing, at each pixel, the colour difference of
the foreground (the screen channel minus the weighted other two) with that of a clean plate: the
matte is one minus their ratio. It then subtracts the screen colour that the matte leaves behind
(the despill), refines the matte with clips and masks, and outputs the premultiplied foreground.
PIKColor is a node group that builds the clean plate from the footage itself, by removing the
foreground and filling the hole with the surrounding screen colour.

## Summary

A keyer separates a foreground filmed in front of a coloured screen from that screen. PIK does it
per pixel against a reference image of the screen, the clean plate (input C). For a blue screen,
the *key* of a colour is its blue minus a weighted sum of its red and green. The screen has a
large key, the foreground a small or negative one, and a mix of both has the key of the mix. So
one minus the key of the foreground over the key of the clean plate is 0 on the screen, 1 on the
foreground, and the coverage in between. Because the reference is a whole image rather than one
colour, uneven lighting of the screen is keyed away as well as the flat parts. Without a clean
plate, a picked screen colour can be used instead.

The matte is computed from the PFg input, a denoised copy of the foreground if there is one, while
the output colour comes from Fg. Optional corrections act on the colour used for the matte only:
Autolevels removes the colour-difference edges of saturated subjects, and Luminance Match keeps
foreground areas that are brighter than the screen. The screen subtraction then removes from Fg
the part of the screen colour that the matte says is still there, so that edges and transparent
areas carry the foreground colour instead of the screen's. RGBA Legal makes sure the result is not
brighter than its alpha.

Matte refinements follow. Clip Black and Clip White stretch the matte; an inside mask forces the
foreground, and an outside mask forces the background. Where the matte is raised, a replace colour
can fill in what the screen subtraction removed. The output is the premultiplied foreground by
default, or any intermediate result (the source, the clean plate, the mattes, a status image), the
unpremultiplied foreground, or a composite over Bg. With Use Bg Luminance and Use Bg Chroma, the
semi-transparent edges also take on the brightness and hue of the background.

PIKColor makes the clean plate. It keys the footage roughly with a PIK of its own, which uses the
footage as its own clean plate, so that only pixels whose key is not positive count as foreground.
It then blacks the foreground out of the original footage and fills the hole by a normalized blur
of the screen around it. A second, wider blur patches holes that the first one could not reach.

## Introduction

This document follows the code of PIK in the order that a render runs it, then describes PIKColor.
The first section covers the inputs and the parameters that are normalized before any pixel is
processed, and the output modes that only show an input. Sections 2 to 10 are the stages of the
keyer on one pixel, in the order of [`keyPixel`](PIK.cpp#L1434-L1501): the key, the screen
subtraction, RGBA Legal and the clamp, the screen matte clip, the inside mask, the outside mask,
the output modes, the Bg luminance and chroma, and finally the unpremultiplied and composite
outputs. Each stage feeds the next one: the key gives the matte that the screen subtraction uses,
and every later stage refines the matte or the colour. PIKColor then gets its own section, since it
is a node graph built from PIK and other plug-ins, followed by how the two are used together. The
last sections cover the edge cases, the cost, how a GPU port would work, the comparison with
the reference host, and where the method comes from. The
figures are drawn as SVG by [`doc/figures.py`](doc/figures.py), a standard-library Python script,
which also renders them to the PNG files shown here (with `rsvg-convert`).

```mermaid
flowchart LR
    pfg[PFg] --> key[2. key]
    c[C or Pick colour] --> key
    fg[Fg] --> ds[3. screen subtraction]
    key -- alpha_key --> ds
    c --> ds
    ds --> legal[4. RGBA Legal, Clamp, premultiply]
    key -- alpha --> legal
    legal --> clip[5. screen matte clip]
    clip --> inm[6. inside mask]
    inm --> outm[7. outside mask]
    outm --> modes[8. output modes]
    modes --> bgl[9. Bg luminance, chroma]
    bgl --> final[10. unpremultiply or composite]
    InM --> inm
    OutM --> outm
    bg[Bg] --> bgl
    bg --> final
```

The graph shows the data flow. The matte comes from PFg and the screen colour; the colour comes
from Fg, minus the screen colour. The masks act on the matte, and Bg only enters at the end.

## 1. Inputs and normalized parameters

All the stages work on finite float samples. The processor reads each input sample and makes it
finite (NaN gives 0, and an infinite value the largest float of its sign); an RGB input has an
opaque alpha ([`readPixel`](PIK.cpp#L1723-L1737)). The output is always RGBA, in 16-bit or float.

Before the pixels, the colour parameters are normalized
([`setValues`](PIK.cpp#L749-L871)). The Alpha Bias $b$ is a colour that the keyer treats as grey:
every PFg and C colour is divided by it, channel by channel, before the key. It is first divided by
its own Rec. 709 luminance [[2]](#ref-2), so that only its hue matters. Let $\hat b = b / Y_{709}(b)$ be the
normalized bias. The Despill Bias $d$ (the Alpha Bias itself if Use Alpha Bias for Despill is
checked, the default) is divided by the same luminance, $\hat d = d / Y_{709}(b)$. With the default
biases (0.5, 0.5, 0.5) both are 1, and nothing changes.

The screen colour $C$ is the C input divided by $\hat b$. With the Pick screen type there is no C:
$C$ is the Color parameter divided by $\hat b$, and the screen type is green if the green of $C$ is
larger than its blue, else blue. The screen channel $k$ is then green or blue, and $o$ is the other
non-red channel (blue for a green screen, green for a blue screen). Let $P$ be the PFg colour
(the Fg colour if PFg is not connected) divided by $\hat b$, and $F$ the Fg colour.

The output modes that show one input run before any keying, in one loop over the render window
([`outputInput`](PIK.cpp#L1637-L1721)):

- **Source**: PFg, or Fg if PFg is not connected (an RGB input is opaque).
- **Source Alpha**: its alpha as a grey image, opaque (white for an RGB input).
- **Clean Plate**: C; with the Pick screen type, the picked colour divided by the Alpha Bias,
  opaque; with C not connected, transparent black.
- **Inside Mask**, **Outside Mask**: the mask as a grey image, opaque.

Source, and the Clean Plate with C connected (and a screen type other than Pick), are also
identities ([`isIdentity`](PIK.cpp#L2441-L2469)): PIK tells the host that the output is that input,
which OpenFX defines as a pass-through of the input unchanged. A host that honours the identity
skips the render and outputs the input as it is: its NaN and infinite samples are not made finite,
and an RGB input gets the alpha that the host's conversion to RGBA gives it, not necessarily an
opaque one. When PIK renders these outputs itself, it does both, as described above. The identity is
kept because it is the spec's pass-through and it costs nothing; the Output Mode hint says the same.

## 2. The key

The key is the heart of the keyer: every later stage refines what it gives. It compares the colour
difference of $P$ with that of the screen colour, as in the colour-difference matte that Smith and
Blinn (1996) [[1]](#ref-1) analyse ([`pullKey`](PIK.cpp#L981-L1007),
[`keyAlpha`](PIK.cpp#L880-L908)).

With the Red Weight $w_r$ and the Blue/Green Weight $w_o$ (0.5 each by default), the key of a
colour $X$ is

```math
K(X) = X_k - w_r\,X_r - w_o\,X_o ,
```

and the matte is

```math
\alpha_K =
\begin{cases}
1 & \text{if } C_k \le 0,\ K(P) \le 0 \text{ or } K^+(C) \le 0,
\\ 1 - \dfrac{K(P)}{K^+(C)} & \text{otherwise,}
\end{cases}
```

where $K^+(C)$ is the key of $C$ with its red and other channel taken as 0 where they are
negative (from version 2; version 1 used $`K(C)`$). Since $K$ is linear, a pixel that mixes the
foreground $S$ with the screen, $`P = a\,S + (1 - a)\,C`$, has

```math
\alpha_K = a \left( 1 - \frac{K(S)}{K(C)} \right) ,
```

which is the coverage $a$ only if the foreground has no key ($K(S) = 0$). A foreground with a
negative key, such as a red subject on a blue screen, reaches $\alpha_K = 1$ before full coverage,
and the edge keeps some screen colour. That is what the weights are for: lowering $w_r$ makes red
subjects less negative, so their edges soften. The figure in section 3 shows this.

Two options correct $P$ before the key (version 2 only). **Autolevels**
([`autolevels`](PIK.cpp#L910-L925)) lowers the two non-screen channels to the smallest of the three
channels, which removes the colour-difference edges of saturated subjects. On a blue screen,
Magenta keeps red and Cyan keeps green, both up to blue. On a green screen, Cyan keeps blue up to
green, and Yellow keeps red, with the part above green halved.

**Luminance Match** ([`luminanceMatch`](PIK.cpp#L947-L969)) helps with foreground areas brighter
than the screen. With the Screen Range $\lambda$ (1 by default), it divides $P$ by $\lambda$; where
$P$ is brighter than $\lambda C$, it instead scales $P$ to the luminance of $\lambda C$, then divides
it by $\lambda$:

```math
P' = s\,P, \qquad s = \begin{cases} \dfrac{Y(\lambda C)}{Y(P)\,\lambda} & \text{if } 0 < Y(\lambda C) < Y(P), \\[1ex] \dfrac{1}{\lambda} & \text{otherwise.} \end{cases}
```

The luminance $Y$ is that of the Colorspace parameter (Rec. 709 [[2]](#ref-2), Rec. 2020
[[3]](#ref-3), or the ACES AP0 or AP1 primaries). With Luminance Level enabled, the
luminances also weigh the excess of the screen channel over the larger of the two others (clamped
to [0, 1]) by the Luminance Level instead of the luminance coefficient of the screen channel
([`matchLuminance`](PIK.cpp#L936-L945), [`screenExcess`](PIK.cpp#L927-L934)). The matte $\alpha$
is then the key of $P'$; the screen subtraction keeps using $\alpha_K$, the key without Luminance
Match. With Luminance Match, a Screen Range of 0 or less makes the matte opaque, $\alpha = \alpha_K = 1$
([`lumMatchOpaque`](PIK.cpp#L874-L875)). With No Key, there is no key at all: the matte is the
alpha of Fg.

## 3. Screen subtraction

The key says how much screen each pixel still contains. The screen subtraction removes that much
screen colour from the foreground colour, which is what makes edges and transparent areas take the
foreground's colour instead of the screen's ([`despill`](PIK.cpp#L1009-L1028)):

```math
D_i = \max\left( 0,\; F_i - (1 - \alpha_K)\,\hat d_i\, C_i \right), \qquad i \in \{r, g, b\},
```

and $D = F$ where $\alpha_K \ge 1$. With Screen Subtraction checked (the default), the output
colour is $D$, which is already a premultiplied colour: on the screen ($\alpha_K = 0$) it is
$F - C \approx 0$. Unchecked, the output colour is $F$, and it is premultiplied by the matte at
the end of stage 4.

The figure shows the default keyer on one row of a synthetic image: a red subject on a blue screen
whose edges are soft over 4 pixels (dashed grey: the true coverage).

![PIK on one row: alpha, the output colour, and the true coverage of a red subject on a blue screen](doc/key-profile.png)

The alpha (black) rises faster than the coverage, because the red subject has a negative key
(section 2). Where it has reached 1, the screen subtraction stops, and the output keeps a little
of the blue screen: the blue bumps at both edges. Inside the subject, the output is the subject's
colour, and on the screen it is 0.

## 4. RGBA Legal and the clamp

After the screen subtraction, the colour may be brighter than its alpha, which an over composite
would turn into a glow. **RGBA Legal** (version 2, on by default) raises the alpha to the
luminance of the screen-subtracted colour where it is lower, $\alpha \gets \max(\alpha, Y(D))$
([`keyPixel`](PIK.cpp#L1455-L1459)). It uses $D$ even with Screen Subtraction off, and then
only changes the alpha.

The **Screen Matte** output is this matte, as a grey opaque image. Then **Clamp** (on by
default) clamps the alpha to [0, 1]. Without Screen Subtraction, the colour $F$ is now premultiplied
by this matte, $`F\,\max(\alpha, 0)`$ ([`premultiplyFg`](PIK.cpp#L1096-L1107)), so that the next stages
edit a premultiplied colour, with or without Screen Subtraction. A negative matte, which only Clamp
off leaves, gives no colour: the premultiplication uses 0 for it, and a later raise of the matte gets
a replace colour only above 0 (section 5).

## 5. Screen matte clip

The matte is now final as a key; the next stages edit it. The first edit stretches it: Clip Black
$m$ and Clip White $M$ (0 and 1 by default) map the matte through a piecewise linear function
([`clipScreenMatte`](PIK.cpp#L1109-L1163)),

```math
\alpha' = \begin{cases} 0 & \alpha \le m, \\ \dfrac{\alpha - m}{M - m} & m < \alpha < M, \\ 1 & \alpha \ge M, \end{cases}
```

with $M$ at least $m + 10^{-4}$. The figure shows it for $m = 0.2$ and $M = 0.8$: noise in the
background below 0.2 goes to 0, and holes in the foreground above 0.8 are filled.

![The screen matte clip for Clip Black 0.2 and Clip White 0.8](doc/clip.png)

Where the clip lowers the matte, the colour is scaled by $\alpha'/\alpha$, which premultiplies it
again. Where it raises the matte by $\Delta = \alpha' - \max(\alpha, 0)$, the screen subtraction has
removed colour that the new matte needs, and Screen Replace puts some back. A negative matte, which
only Clamp off leaves, has no colour to make up for, so only the part of the raise above 0 counts
([`addReplaceColor`](PIK.cpp#L1047-L1094)). Call $D_0$ the colour at the end of stage 4, which the
replace colours start from: $D$ with Screen Subtraction, $`F\,\max(\alpha, 0)`$ without. In the colour
outputs (Premultiplied, Unpremultiplied and Composite) the output colour gets:

- **None**: nothing;
- **Source**: $`\dfrac{\Delta}{1 - \max(\alpha, 0)}\,(F - D_0)`$, the share of the raise in what stage 4
  removed from Fg;
- **Hard Color**: $`\Delta\,R`$, with $R$ the Screen Replace Color;
- **Soft Color** (the default): $`\Delta\,\hat R\,Y(F)`$, with $\hat R$ the replace colour
  normalized to unit luminance ([`normalizeReplaceColor`](PIK.cpp#L1510-L1537)), so that it takes
  the brightness of the foreground.

Source restores the colour that the screen subtraction took away, in proportion: the matte had
$1 - \alpha$ left to rise, and it rises by $\Delta$ of it, so the same fraction of $F - D_0$ comes
back. A matte raised to 1 gives back $F$ itself, the foreground before the subtraction, and a matte
raised halfway gives back half of the removed screen colour. Without Screen Subtraction,
$`F - D_0 = F\,(1 - \alpha)`$, so Source adds $`\Delta\,F`$ and the colour is $`F\,\alpha'`$. Version 1
adds $`\Delta\,F`$ with Screen Subtraction too, which puts back the foreground colour on top of the
subtracted one: a matte raised to 1 then gives $`D + (1 - \alpha)\,F`$, which is $F$ only where the
screen colour equals the foreground colour.

## 6. Inside mask

After the clip, the masks impose what the key cannot know. The masks are single-channel inputs,
clamped to [0, 1], and each value is read as a coverage: the fraction of the pixel that the mask
says is certainly foreground, or certainly background. The inside mask (InM, a holdout or core
matte) marks areas that are certainly foreground. Its coverage $m_{in}$ and that of the matte
combine as the union of two independent coverages ([`applyInsideMask`](PIK.cpp#L1165-L1210)):

```math
\alpha' = \alpha + m_{in} - \alpha\,m_{in} = 1 - (1 - \alpha)(1 - m_{in}) .
```

The pixel is uncovered only where neither the key nor the mask covers it. The result is 1 where
either is 1, the matte where the mask is 0, and it is smooth in both, so a soft holdout adds a soft
amount everywhere, also over a semi-transparent edge. The clip leaves the matte in [0, 1], even
with Clamp off, so $\alpha'$ is in [0, 1] too.

The output colour $O$ is blended by $m_{in}$ towards the opaque pixel $Q$, in the colour outputs:
$`O \gets O + m_{in}\,(Q - O)`$. The opaque pixel is the colour of
stage 4 made opaque with the Inside Replace method and colour, from the matte that the screen
subtraction used, $\alpha_0 = \alpha_K$ clamped to [0, 1] (or the matte of stage 4 without Screen
Subtraction): None gives $D_0$, Source gives $F$, Hard Color $`D_0 + (1 - \alpha_0)\,R`$ and Soft
Color $`D_0 + (1 - \alpha_0)\,\hat R\,Y(F)`$, with the replace colours of section 5. Where the mask is 1,
the pixel is the opaque foreground whatever the clip did to it. The opaque pixel is built from
$\alpha_0$, not from the matte after RGBA Legal or the clip, so the replace colour fills the
coverage that the screen subtraction took out. Where the clip changed nothing and the matte is
still $\alpha_0$ (neither Luminance Match nor RGBA Legal changed it), the blend adds
$\Delta = \alpha' - \alpha$ times the replace colour, as the clip does. With Source Alpha set to
Add to Inside Mask, the alpha $a$ of Fg is added to the inside mask in the same way, as the union
$`m_{in} + a - m_{in}\,a`$, before the mask is used.

## 7. Outside mask

Then the outside mask (OutM, a garbage matte) marks areas that are certainly background. A garbage
matte of coverage $m_{out}$ holds out that fraction of the pixel, so the pixel keeps the fraction
$1 - m_{out}$ of its matte and of its colour ([`applyOutsideMask`](PIK.cpp#L1212-L1248)):

```math
\alpha' = \alpha\,(1 - m_{out}), \qquad O \gets O\,(1 - m_{out}) .
```

The colour stays a premultiplied colour of the new matte, and the rule is smooth in both. It is
applied after the inside mask, so it wins where both are set: where the outside mask is 1, the
output is transparent black.

## 8. Output modes

The matte and the colour are now final, and the Output Mode decides what to write
([`outputMatteOrSetAlpha`](PIK.cpp#L1368-L1403)):

- **Status**: a diagnostic image: black where the matte was 0, white where it was 1, grey where it
  was in between, green where the screen matte clip changed it, more blue where the inside mask
  raised it, and more red where the outside mask lowered it (its green and blue are taken out).
- **Combined Matte**: the final matte as a grey opaque image.
- **Intermediate**: the Fg colour (not screen-subtracted) with the matte as alpha, for multi-pass
  keying.

The colour outputs continue. The alpha is the matte, and the **Premultiplied** output (the default) is the result at this
point, unless Use Bg Luminance or Chroma is checked.

## 9. Bg luminance and chroma

The two Use Bg options blend the edges with the background before the composite. This can hide the
fringes that a bright or dark screen leaves on the edges. Both work in CIE xyY, which separates the
luminance $Y$ from the chromaticity $(x, y)$ ([`applyBgLuminanceChroma`](PIK.cpp#L1338-L1366),
[`rgbToxyY`](PIK.cpp#L1258-L1297), [`xyYToRGB`](PIK.cpp#L1299-L1336)). With $a = \max(0, \alpha)$,
and $(Y_B, x_B, y_B)$ the Bg colour in xyY:

```math
\begin{aligned}
\text{Use Bg Chroma:} &\quad (x, y) \gets a\,(x, y) + (1 - a)\,(x_B, y_B) \quad \text{where } Y_B > 0,
\\ \text{Use Bg Luminance:} &\quad Y \gets Y \left( a + 5.38845\,(1 - a)\, Y_B \right) .
\end{aligned}
```

The constant 5.38845 is the inverse of about 0.1856: a transparent edge keeps its luminance over a
Bg of luminance 0.1856 (an 18 % grey), and gets darker or brighter over a darker or brighter Bg.
Version 1 converts Bg from Rec. 709 whatever the Colorspace.

## 10. Unpremultiplied and Composite

The last stage produces the two remaining outputs
([`unpremultiplyOrComposite`](PIK.cpp#L1405-L1432)). **Unpremultiplied** divides the colour by the
alpha (0 where the alpha is not positive). **Composite** puts the result over Bg,
$`O + B\,(1 - \alpha)`$ for the four channels, or Bg where the alpha is not positive: its alpha is
that of the composite, the matte over the Bg alpha, which is opaque for a Bg without alpha. Where
Bg has no sample (outside its region of definition), it is transparent, as any input there. Since
the composite holds both images, its region of definition is the union of those of Fg and Bg
([`getRegionOfDefinition`](PIK.cpp#L2407-L2422)), and where Fg has no sample the output is Bg; the other
outputs keep the region of definition of Fg. The result is then converted to the output depth.

## PIKColor: making the clean plate

PIK needs a clean plate, and a real one is rarely available: the camera moves, or the light
changes. PIKColor ([`PIKColor.py`](PIKColor.py)) makes one from the footage itself. It is a
PyPlug, a node graph exported from Natron, so its graph is read from the file rather than written
as code. The file is generated and must not be edited by hand; [`PIKColor.txt`](PIKColor.txt)
lists the hand edits that a new export has to keep.

```mermaid
flowchart TB
    src[Source] --> grade["Grade: × Lights + Darks, clamp black"]
    grade --> clamp[Clamp ≥ 0]
    clamp --> pik["PIK: Fg = PFg = C = graded Source, InM, weights 1, RGBA Legal off"]
    inm[InM] --> pik
    pik --> inv["Invert alpha: the screen matte"]
    inv --> erode[ErodeBlur 5: alpha eroded by Erode]
    src --> sc3[Source RGB + screen matte alpha]
    erode --> sc3
    sc3 --> pm[Premult: foreground blacked out]
    pm --> blur["Blur Size (FIR Gaussian)"]
    blur --> unp[Unpremult: the filled plate]
    unp --> holes["holes: where its red is 0, grown by FilterErodeCImg (Filter, Patch Black)"]
    unp --> cc1[plate + filled mask]
    cc1 --> wide["Blur Size × 3 × Patch Black, Unpremult"]
    wide --> patch[wide plate in the holes]
    holes --> patch
    patch --> over[over the plate]
    cc1 --> over
    over --> cc2[alpha: the eroded screen matte]
    erode --> cc2
    cc2 --> lvl[Grade × Level]
    lvl --> out[Output]
```

The graph runs top to bottom. First the footage is graded by Lights (a multiplier) and Darks (an
offset), clamped at 0, and keyed by an internal PIK
([`PIK2`](PIKColor.py#L781-L818)) whose Fg, PFg and C are all the graded footage, with both
weights at 1 and RGBA Legal off. With $C = P$ the key gives
$\alpha_K = 1 - K(P)/K(P) = 0$ wherever the key of the pixel is positive (screen-like pixels), and
1 where it is not (the foreground, and the inside mask). Grading changes which pixels have a
positive key: lowering the Darks of the screen channel pushes dark screen-like pixels out of the
screen. Inverting this alpha gives the screen matte (1 on the screen), which Erode shrinks
(ErodeBlur 5, the pixels outside the image being the nearest pixel, so that the matte is not
eroded from the image border).

The clean plate itself is a normalized blur. The ungraded footage is multiplied by the screen
matte, which blacks the foreground out, then blurred by Size $z$ (10 by default) and divided by the
blurred matte (Premult, Blur, Unpremult). Each pixel of the hole thus gets the average colour of the
screen around it, weighted by distance. The figure shows the blue channel of one row: a screen with
a gradient, and a 39-pixel subject in the middle.

![PIKColor on one row: the source, the screen matte, the clean plate and the true screen](doc/clean-plate.png)

Near the edges of the subject, the plate continues the screen with the colour of its border.
Further in than the reach of the blur ($`1.5\,z`$), no screen pixel is left, and the plate is
black. These are the black holes that **Patch Black** $p$ fills. A mask of the holes (where the red of
the plate is 0) is grown by a FilterErodeCImg with the Gaussian filter (a maximum weighted by
$2^{-(2d/D)^2}$ at the distance $d$, with $D = 2r + 1$ for a growth $r$), by $`2p\,z/5`$ with
Filter checked (the default), else by $z/5$. A second plate made with a blur of size $`3p\,z`$ is put over
the first one there. Finally, the alpha of the output is the eroded screen matte, and Level scales
the whole result.

The parameters are Screen Type (Blue by default), Size, Darks and Lights, Erode, Patch Black (0 by
default, no patch), Filter, and Level ([`PIKColor.py`](PIKColor.py#L42-L221)).

Erode1 is an ErodeBlur, which takes the pixels outside the image as the nearest pixel: a screen
matte that reaches the border of the image stays 1 there whatever Erode is, and so does the clean
plate. The holes are grown by a FilterErodeCImg, a weighted maximum, so that a growth of $r$ pixels
moves the edge of the mask by $r$ with a soft transition of about one pixel.

## Using PIK and PIKColor together

The two nodes share their source. PIKColor's Source and PIK's PFg should be the same image: the
footage, or better a denoised copy, since noise would end up in both the plate and the key. Fg
is the original footage, which gives the output colour. PIKColor's output goes into PIK's C, and
both nodes get the same Screen Type, and the same inside mask if there is one.

```mermaid
flowchart LR
    plate[footage] --> dn[denoise, optional]
    dn --> pc[PIKColor]
    dn -- PFg --> pik[PIK]
    pc -- C --> pik
    plate -- Fg --> pik
    core[inside mask] -- InM --> pc
    core -- InM --> pik
    garbage[outside mask] -- OutM --> pik
    bg[background] -- Bg --> pik
    pik --> comp[over the background]
```

The workflow tunes PIKColor from its first parameter to its last while viewing PIK's matte. Lower
the Darks of the screen channel (blue for a blue screen) until the background of the matte starts
to change, then back off a step. Remove the remaining discoloured edges with the other Darks and
Lights, then with Erode, and fill black holes with Patch Black. In PIK, the weights then soften
hard edges and the clip and masks clean up the matte.

## Edge cases

**NaN and infinite samples.** Inputs are made finite before keying (section 1), and every stage
keeps its results in the float range, so the output is finite. The exception is the identity
outputs (Source, and Clean Plate with C connected) in a host that passes them through without
rendering: they keep the input samples as they are, NaN and infinity included (section 1).

**C without a sample.** Where C has no sample (outside its region of definition, when C is smaller
than Fg), the screen colour is transparent black, which is what an image is there. Its key is not
positive, so the matte is opaque, and the screen subtraction leaves the colour as it is. To key
against the colour at the edge of C instead, extend C with AdjustRoD (Border Conditions: Nearest).

**Screen Subtraction off.** The colour is $`F\,\alpha`$ from the end of stage 4, so the clip and the
masks edit it as they edit the screen-subtracted colour: where they lower the matte from $\alpha$ to
$\alpha'$, the colour is $`F\,\alpha'`$, and where the clip raises it by $\Delta$, the replace colour is
added to $`F\,\alpha`$ (Source gives $`F\,\alpha'`$, Hard Color $`F\,\alpha + \Delta\,R`$). The inside mask
blends towards the opaque pixel, $F$ for Source.

**Extreme parameters.** Weights are limited so that the keys stay finite. Biases below $10^{-4}$
count as $10^{-4}$, and huge biases are bounded so that their luminance is finite. A replace colour
with no luminance is replaced by white when it is normalized.

**Versions.** Version 1 has no Luminance Match, Luminance Level, Autolevels or RGBA Legal (they are
hidden and off). It uses $K(C)$ rather than $K^+(C)$ in the key, and Rec. 709 for the Soft Color
replace colours and the Bg conversion. Version 1 also keeps the mask and Source rules of version 1.0:
the inside mask raises the matte to $\max(\alpha, m_{in})$ and adds $\Delta$ times the Inside Replace
colour, Add to Inside Mask uses the larger of the mask and the Fg alpha, the outside mask lowers the
matte to $\min(\alpha, 1 - m_{out})$ and scales the colour by the same ratio, and Source adds
$`\Delta\,F`$.

## Cost

PIK is a point operation: each output pixel reads one sample of each input at the same position,
so the region of interest of each input it reads is the render window (within the input's region
of definition); PFg with No Key, and Bg without the Bg options or the Composite output, are not
read. The cost is a few tens of
floating-point operations per pixel. The xyY conversions of Use Bg Luminance and Chroma roughly
double it. PIKColor costs much more, because of its blurs: two Gaussian blurs of the whole image
($z$ and $`3p\,z`$), an erosion and a smoothing of the alpha, plus a PIK and a dozen
point operations.

## Porting to the GPU

The cost above already says most of what a GPU port involves: PIK is a point operation, and a
point operation is the simplest thing to port. Each output pixel reads one sample of each input at
its own position and computes [`keyPixel`](PIK.cpp#L1434-L1501) from them, a few tens of
operations with no loop over neighbours. A port is easy, but on its own it gains little: on the
CPU the render is already limited by reading up to six images and writing one, and copying them to
a GPU and back would cost more than the keying. It pays off when the host keeps the images on the
GPU, as in a node graph that renders on the GPU from end to end, where a CPU-only keyer forces two
copies. PIKColor is a node group of other plug-ins (see "PIKColor: making the clean plate"), so its blurs and erosions
would come from ports of those plug-ins, not from a port of PIK.

**What each stage becomes.** All the stages, from the reading of the samples (section 1) to the
composite (section 10), run in one kernel with one thread per output pixel: there is no scatter,
no reduction and no intermediate image. The memory traffic is one read of each input that the
render uses and one write of the output. The outputs that only show an input (section 1) are
copies. The parameters normalized before the render ([`setValues`](PIK.cpp#L749-L871)) stay on the
host and reach the kernel as a small block of constants.

**Precision and determinism.** Two parts of the CPU code need care. The keys are computed in
double, with weights limited to about $1.3 \times 10^{269}$, so that any finite float sample gives a
finite key ([`keyAlpha`](PIK.cpp#L880-L908)). In float, which Metal imposes (it has no double)
and consumer CUDA and OpenCL devices favour (their double is slow), a weight far outside the usual [0, 1] can make a key overflow to infinity; the kernel then
needs guards that keep the ratio of the two keys finite, and it gives the CPU's result for every
weight of a usable size. The second part is the handling of NaN
and infinity: every sample is made finite when it is read (NaN becomes 0, infinity the largest
float, [`readPixel`](PIK.cpp#L1723-L1737)), and this test is exactly what fast-math compilation
removes, since it lets the compiler assume that there are no NaNs. The kernels must therefore be
built without `--use_fast_math` (CUDA), without `-cl-fast-relaxed-math` or `-cl-finite-math-only`
(OpenCL), with fast math turned off in the Metal compile options (it is on by default), and in
GLSL, where NaN support depends on the implementation, the test is best written on the bits of
the sample (`floatBitsToUint`). Since each pixel is computed alone, the result is deterministic;
it differs from the CPU's only in the rounding of the float keys.

**CUDA, Metal, OpenCL and OpenGL.** Nothing in PIK needs a library or a feature that one API lacks:
no FFT, no double once the keys are in float, no sampling between pixels (every input is read at
the pixel's own position, so a `texelFetch` or a buffer read, never a filtered texture lookup).
The per-pixel function is plain float arithmetic, so one source shared by CUDA C++, OpenCL C and
the Metal Shading Language, with a few macros, is realistic; GLSL needs its own copy of it, or a
translation. PIK maps directly to a fragment shader, one pass with the inputs as textures, which
works with the OpenGL of every platform, including the OpenGL 4.1 of macOS. OpenGL is therefore
the first target: it is the one GPU API that the Shadertoy plug-in of this repository already
uses, and the cheapest to support. It covers Natron and the other hosts with an OpenGL render, but
not Resolve, which never renders with OpenGL enabled (see README-hosts.txt) and renders on the GPU
only through the buffer APIs; those, from the shared source, are what bring the GPU port to
Resolve.

**OFX integration.** The plug-in sets `kOfxImageEffectPropOpenGLRenderSupported` on its
descriptor, and, for the buffer APIs, the OFX 1.5 properties of `ofxGPURender.h`:
`kOfxImageEffectPropCudaRenderSupported` (with `kOfxImageEffectPropCudaStreamSupported`),
`kOfxImageEffectPropMetalRenderSupported` and `kOfxImageEffectPropOpenCLRenderSupported`. In a
render action, `kOfxImageEffectPropOpenGLEnabled`, `kOfxImageEffectPropCudaEnabled`,
`kOfxImageEffectPropMetalEnabled` or `kOfxImageEffectPropOpenCLEnabled` tells it that the images are
on the GPU. With OpenGL it loads the input textures through the `kOfxOpenGLRenderSuite` and builds
its shader in `kOfxActionOpenGLContextAttached`; with the others it enqueues its kernel on the
host's `kOfxImageEffectPropCudaStream`, `kOfxImageEffectPropMetalCommandQueue` or
`kOfxImageEffectPropOpenCLCommandQueue`. The CPU render stays as the fallback: it is what every
OFX 1.4 host, which knows none of these properties, runs, and what the plug-in runs when the host
does not enable a GPU API for a render. The identity outputs (Source, and Clean Plate with C
connected) need no GPU code, since the host passes their input through. Natron 2.6 renders OFX
plug-ins with all four APIs. PIK has no OpenGL render today, so there is nothing to reuse.

**Effort and order.** The port is small for one API and medium for all four, most of it host code
rather than kernel code. The order follows the stages: the key, the screen subtraction and the
Premultiplied output first, which cover the default render; then the clip, the masks and the
replace colours; then the Bg options and the Unpremultiplied and Composite outputs; and last the
outputs that only show an input.

## Known differences from the reference host

The compatibility tests compare PIK with the reference host's colour-difference keyer on
thirty-four cases. Thirty-three are in the Premultiplied output: both screen types, RGBA Legal off,
no screen subtraction, Luminance Match with several screen ranges and luminance levels, a screen
colour with negative components, Autolevels with each override, lowered weights, three cases
without screen subtraction that use the screen matte clip, the outside mask, or both, with Hard
Color screen replace, and ten cases with screen subtraction that use the masks and the Source
replace method. These are the outside mask; the inside mask with Hard Color (with RGBA Legal on and
off) and with Source; the inside mask after Clip Black lowered the matte, and after Clip White raised
it with Hard Color; both masks; Add to Inside Mask, with and without an inside mask; and Clip White
with Screen Replace Source. The last one is the Clean Plate output with C disconnected. All of them
agree within $10^{-3}$ on the four channels, and no difference with that keyer is known.

That keyer has a Screen Subtraction switch but no clip, masks or replace colours. The reference
host's other keyer has those, and always subtracts the screen. Measured on it, the clip, the masks,
Add to Inside Mask and the Source and Hard Color replace methods follow the rules of sections 5 to
7: where the clip lowers the matte from $\alpha$ to $\alpha'$ (with a replace colour), the
premultiplied colour is scaled by $\alpha'/\alpha$; where the clip raises it by $\Delta$, Hard Color
adds $`\Delta\,R`$ and Source adds $\Delta/(1 - \alpha)$ of the removed colour; the inside mask gives
the union of the coverages and blends towards the opaque pixel built from $\alpha_0$, and the outside
mask multiplies the matte and the colour. The cases with the clip and the masks therefore compare
PIK with the colour-difference keyer followed by these rules. The Soft Color replace colours, the Bg
options, the other output modes and the Alpha Bias are not compared.

One behaviour of that other keyer differs from PIK, which keeps its own rule: Replace None, where
the clip lowers the matte. The other keyer leaves the premultiplied colour as it is and then raises
the alpha to the largest colour component, which undoes part of the clip wherever colour is left.
PIK scales the colour by $\alpha'/\alpha$ with every replace method, so the output is a valid
premultiplied colour and Clip Black means the same whatever the replace method.

Version 1 keeps the mask and Source rules that PIK had before (see the versions in
[Edge cases](#edge-cases)), which differ from that keyer's.

PIKColor was compared with the reference host's clean-plate group on a 128 by 96 blue screen with
three hard-edged subjects (radii 4, 9 and 24 pixels), by default and with Erode 0.5, 2 and 4.5,
Patch Black 1 (with and without Filter), Patch Black 2.5 with Erode 1.5, and Size 4 with Patch
Black 3. The colour outside the subjects agrees within $2\times10^{-4}$, and the alpha within
$10^{-4}$, except with Erode 0.5, where the edge of the matte differs by up to 0.002: ErodeBlur's
own documented difference at sizes up to 1 pixel.

The colour differs inside the largest subject, at the edge of its black hole. There the blurred
screen matte that the plate is divided by is not 0 but tiny, $10^{-9}$ to $10^{-7}$ (below the
float epsilon, $1.2\times10^{-7}$). PIKColor's Unpremult leaves the colour of such a pixel
undivided, so it stays black, while the reference divides it and gets the screen colour of that
place: by default, a one-pixel ring of 16 pixels around the hole, black in PIKColor and the screen
colour in the reference (a difference of up to 0.7), 44 pixels with Erode 2 and 68 with Erode 4.5.
Divided, these pixels agree with the reference within $1.1\times10^{-7}$; where the blurred matte is
exactly 0, both are black. With Patch Black the ring is not a hole (its red is tiny but not 0), but
it still shows. The soft edge of the grown hole mask lets $1 - w$ of the black ring through ($w$,
the weight of the grown mask there, one pixel from the hole: about 0.97 with Filter, 0.90 without,
at Size 10 and Patch Black 1), and the wide blur of the patch averages it in, so the patched inside
of the subject differs by up to 0.03 with Filter and 0.08 with Filter off, the most on the ring
(0.01 elsewhere). Size 4 with Patch Black 3 agrees everywhere.

## Origins

PIK is inspired by two image-based keyers, Paul Lambert's IBK and Pieter Van Houte's KAK for
Fusion, which both key the footage against a clean plate rather than a single screen colour. Its
key comes from a formula that Tony Iraoka published in 2015, when he broke IBK down for a green
screen [[4]](#ref-4):

```math
\alpha =
\begin{cases}
1 & \text{if } A_g - A_r\,rw - A_b\,gbw \le 0,
\\ \mathrm{clamp}\left( 1 - \dfrac{A_g - A_r\,rw - A_b\,gbw}{B_g - B_r\,rw - B_b\,gbw} \right) & \text{otherwise,}
\end{cases}
```

where $A$ is the pre-processed foreground, $B$ the clean plate, $rw$ the red weight and $gbw$ the
green/blue weight. With $A = P$, $B = C$, $w_r = rw$ and $w_o = gbw$, this is the matte
$\alpha_K$ of section 2 followed by the clamp of section 4. PIK adds the guards for a screen colour
without key and, from version 2, takes the negative components of the screen colour as 0.

Two rules that act after the key were PIK's own design, added in October 2016: the inside and
outside masks bounded the matte, as $\max(\alpha, m_{in})$ and $\min(\alpha, 1 - m_{out})$, and the
Source replace method added $`\Delta\,F`$ where the matte was raised. Version 1 keeps them, so that
saved projects render the same. Version 2 replaces them with better rules: the masks combine with
the matte as coverages, smoothly in both ([section 6](#6-inside-mask) and
[section 7](#7-outside-mask)), and Source puts back the colour that the screen subtraction removed
([section 5](#5-screen-matte-clip)).

For further reading, an IBK tutorial on image-based keying [[5]](#ref-5) and a video of the
basic IBK workflow [[6]](#ref-6) show how the keyer and its clean plate are used, and
the "IBK stacked technique" [[7]](#ref-7) stacks several keying passes for difficult footage.

## References

<a id="ref-1"></a>[1] A. R. Smith and J. F. Blinn, "Blue screen matting", Proceedings of SIGGRAPH 96,
pp. 259-268, 1996, [doi:10.1145/237170.237263](https://doi.org/10.1145/237170.237263).

<a id="ref-2"></a>[2] ITU-R Recommendation BT.709, "Parameter values for the HDTV standards for production
and international programme exchange", [itu.int/rec/R-REC-BT.709](https://www.itu.int/rec/R-REC-BT.709).

<a id="ref-3"></a>[3] ITU-R Recommendation BT.2020, "Parameter values for ultra-high definition television
systems for production and international programme exchange",
[itu.int/rec/R-REC-BT.2020](https://www.itu.int/rec/R-REC-BT.2020).

<a id="ref-4"></a>[4] T. Iraoka, "secret of IBK", tiraokan. (blog), July 2015,
[tiraoka.blogspot.com/2015/07/secret-of-ibk.html](https://tiraoka.blogspot.com/2015/07/secret-of-ibk.html).

<a id="ref-5"></a>[5] The Foundry, "Image-Based Keying", Getting Started tutorial (archived
copy of 2018),
[web.archive.org](http://web.archive.org/web/20180324122402/http://help.thefoundry.co.uk:80/nuke/content/getting_started/tutorial3/image_based_keying.html).

<a id="ref-6"></a>[6] Foundry, "Basic Workflows: Image Based Keyer (IBK) (Part 1)", video,
[youtube.com/watch?v=-GmMC0AYXJ4](https://www.youtube.com/watch?v=-GmMC0AYXJ4).

<a id="ref-7"></a>[7] Compositing Mentor, "Advanced Keying Breakdown: ALPHA 1.4 - IBK Stacked
Technique", July 2014,
[compositingmentor.com](https://compositingmentor.com/2014/07/19/advanced-keying-breakdown-alpha-1-4-ibk-stacked-technique/).
