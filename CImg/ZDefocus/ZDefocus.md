# ZDefocusCImg: the algorithm

## TL;DR

ZDefocusCImg blurs an image according to a depth map, as a lens with a shallow depth
of field would. It gives each pixel a blur radius from its depth with the thin-lens formula,
groups the pixels into depth layers of equal blur, blurs each layer with the aperture (a disc,
a Gaussian, a polygonal iris or a user kernel), and stacks the blurred layers from far to near
with the "over" operator, so that a blurred foreground covers the background behind it.
[ZDefocusCImg and DefocusCImg: a tutorial](ZDefocus-tutorial.md) shows how to set it up, step by
step, on real plates.

## Summary

A camera lens focused at some distance renders each point of the scene as a small disc, the
circle of confusion, whose radius is proportional to the difference between the inverse
distance of the point and the inverse distance in focus. ZDefocusCImg reads this distance from
its Depth input, which may hold a depth, a disparity or a blur directly (the Math parameter),
and computes the signed blur radius of every pixel: positive in front of the focus plane,
negative behind it, zero in focus. `Size` is the blur radius of the objects at infinity (a
negative Size is 0, no blur), and `Maximum Size` caps it.

Blurring every pixel with its own kernel would be slow and would let colours leak across depth
edges, so the plug-in quantizes the blur radii into a small number of kernel levels on each side
of the focus, finer near the focus than far from it. All the pixels of a level form a slice,
and all of them get the same kernel. The slices are processed from the farthest to the nearest:
each one is cut out of the image with its mask, blurred, and merged over what is already there.
A last channel accumulates the coverage of the merged slices, and the result is divided by it,
which fills the holes that nearer slices leave in the farther ones without dark halos.

Two refinements keep the depth edges plausible. Before a blurred slice in front of the focus is
merged, the background that it hides is estimated from the farther pixels around it and filled
in, so that a blurred foreground becomes transparent near its edges instead of keeping a hard
inner edge (Fill Foreground). And the pixels that the defocus does not blur get a very small
blur of their own (Blur Inside), so that nothing near the focus is sharper than the focus itself.

The aperture decides the shape of the bokeh. The Disc is an exact antialiased ellipse, computed with
prefix sums of nested boxes, the Gaussian is separable, and both switch to a fast Fourier transform
(FFT) convolution of the same kernel when the kernel is large enough for it to be cheaper; the
polygonal (Bladed) and user (Image) kernels are convolved directly or with the FFT by the same cost
rule. A gamma correction and a bloom can brighten the highlights before the blur, so that they show
the shape of the aperture. The output is the merged result divided by its coverage, with the gamma
correction inverted, unpremultiplied if the Source was, and mixed with the Source through the Mask
and Mix.

## Introduction

This document describes the plug-in for a maintainer who reads its code for the first time. It
follows the code: each numbered section explains one stage of the render, in the order in which
[`ZDefocusPlugin::renderResult()`](CImgZDefocus.cpp#L1593-L1667) runs them, and links to
the lines that implement it, in [CImgZDefocus.cpp](CImgZDefocus.cpp) and in
[CImgAperture.h](../CImgAperture.h), which holds the apertures and the image loading and
output functions that other lens blurs can share.

A review of previous work comes first: it places ZDefocusCImg in the literature on depth of
field, so that the reader knows the existing approaches and their limits before meeting the
choices this plug-in makes. The numbered sections then follow the code. The first one gives the
physical model, since every later formula derives from it, and the second gives an overview of
the whole pipeline as a flowchart. The sections that follow take the stages one by one: the
render setup, the loading of the Source, the blur radius of each pixel, the kernel levels and
the slices, the gamma correction and the bloom, the processing of each slice (its kernel, the
choice between a direct convolution and the FFT, the fill of the hidden background, the merge,
and Blur Inside), and the output. The setup outputs, which show the intermediate results instead
of the defocused image, come next, and then a reference list of the parameters. Section 8.7
gives the variants of the apertures that only DefocusCImg, the lens blur without depth, uses.

The last part steps back from the code: the edge cases and how each one is handled, the cost of
a render, what a port to the GPU would take, the known differences from the reference host whose
parameters ZDefocusCImg follows, and the limitations that every slice-based depth of field
shares. It ends with the references.

## Previous work

Blurring a single image by its depth, without colours leaking across the depth edges and with a
believable view behind a blurred foreground, is an old problem, and ZDefocusCImg follows one of the
families of methods that address it. This section reviews them, from the foundations to the learned
methods, and says where ZDefocusCImg stands relative to each. The bullets are ordered by topic;
within each bullet the methods are in chronological order, except that the papers of one group are
kept together.

### Foundations

- **Thin lens and post-process blur.** Potmesil and Chakravarty introduced the lens and aperture
  camera model and the first post-process depth of field: each pixel of a pinhole rendering is
  spread by its circle of confusion (CoC, a scatter) [[1]](#ref-1) (1981), [[2]](#ref-2) (1982). It
  is the model of section 1; it has no partial occlusion and leaks intensity.
- **Ground truth.** Distributed ray tracing samples the lens and gets visibility right
  [[3]](#ref-3) (1984); the accumulation buffer averages renderings from many lens positions
  [[4]](#ref-4) (1990). Both are references for what an image-space method approximates; neither
  applies to a single image plus depth.
- **Compositing and normalization.** The "over" operator and premultiplied alpha [[5]](#ref-5)
  (1984) are the merge of section 8.5; dividing a blurred signal by the blurred certainty (the
  coverage channel of ZDefocusCImg) is the normalized convolution of Knutsson and Westin
  [[6]](#ref-6) (1993).

### Layered (slice-based) image-space methods: the family of ZDefocusCImg

- Scofield splits the image into depth layers, blurs each with an FFT and composites them back to
  front [[7]](#ref-7) (1992): the direct ancestor of ZDefocusCImg.
- Barsky and colleagues surveyed camera models and image-based techniques [[11]](#ref-11) (2003),
  [[12]](#ref-12) (2003) and analysed the two artifacts of layered methods [[13]](#ref-13) (2003),
  [[15]](#ref-15) (2005): *discretization* (seams and dark or transparent bands between depth
  slices, section 16.1) and *occlusion* (missing hidden background, section 8.5), with fixes by
  object identification and by extending slices under their occluders. Their vision-realistic
  rendering uses the same depth-sliced blur with measured eye point spread functions (PSFs)
  [[14]](#ref-14) (2004). Barsky and Kosloff later surveyed depth of field algorithms
  [[16]](#ref-16) (2008).
- Kraus and Strengert split the image into sub-images by depth with smooth matting functions, blur
  them with a pyramid (down- and up-sampling) normalized by alpha, fill the disoccluded regions by
  pyramidal interpolation, and composite them [[21]](#ref-21) (2007). It is the closest published
  relative of ZDefocusCImg; it already contains the hole filling of section 8.5, and its smooth
  matting functions blend neighbouring sub-images, where the slices of ZDefocusCImg have hard steps
  (section 6).
- Kosloff, Tao and Barsky spread rectangles in constant time per pixel on layered scenes
  [[27]](#ref-27) (2009). Schedl and Wimmer render separate depth layers and blur them with
  recursive Gaussians to solve partial occlusion [[31]](#ref-31) (2012), [[32]](#ref-32) (2013);
  Selgrad et al. filter depth-peeled layers [[38]](#ref-38) (2015); Franke et al. splat on multiple
  layers with tiles [[43]](#ref-43) (2018). These assume a renderer that can output hidden layers,
  which a compositor rarely has.

### Gather and scatter on a single layer

- **Gather** (each output pixel averages its neighbours): Rokita used repeated small convolutions
  [[8]](#ref-8) (1993), [[9]](#ref-9) (1996); Demers' survey classifies the approaches (ray
  tracing, accumulation buffer, layered, forward-mapped "scatter" and reverse-mapped "gather"
  z-buffer) [[17]](#ref-17) (2004); Hammon blends sharp, small-blur and large-blur images with a
  smoothed near-field CoC [[23]](#ref-23) (2007); Zhou et al. weight a separable gather by depth to
  reduce leakage [[22]](#ref-22) (2007); Lee et al. gather from anisotropically filtered mipmaps
  [[25]](#ref-25) (2009).
- **Scatter** (each input pixel spreads its CoC): Shinya's ray distribution buffer stores per-pixel
  lens-ray visibility to fix the visibility errors of post-filtering [[10]](#ref-10) (1994); Lee,
  Kim and Choi splat points on per-pixel layers [[24]](#ref-24) (2008); Leimkühler et al. splat
  sparse Laplacian kernels and integrate, at a constant cost per pixel [[42]](#ref-42) (2018).
- **Scatter-as-gather in games**: separate near and far fields, tile-based maximum CoC, dilation,
  and gathering only neighbours whose CoC reaches the pixel [[34]](#ref-34) (2013), [[35]](#ref-35)
  (2014), [[40]](#ref-40) (2018); a single-pass spiral gather [[41]](#ref-41) (2018). These are
  fast and smooth but use heuristics for occlusion; the hidden background of the near field is
  guessed from neighbours. ZDefocusCImg handles the occlusion by merging its slices instead;
  it also estimates the hidden background from the pixels around it, but only from those behind the
  slice and not blurrier than it (sections 8.2 and 8.5).
- **Bokeh shapes**: polygonal apertures with separable or skewed box passes [[30]](#ref-30) (2012),
  spectral bokeh with lens stops and aberrations [[33]](#ref-33) (2013), variable circular kernels
  [[36]](#ref-36) (2014), low-rank separable approximations of arbitrary kernels [[37]](#ref-37)
  (2015), and circular bokeh with complex separable kernels [[39]](#ref-39) (2017). ZDefocusCImg
  approximates none of its kernels with separable or box passes: its Disc is exact (a sum of row
  boxes, not an approximation), and its other apertures are convolved directly or with the FFT
  (sections 8.3 and 8.4).

### Diffusion

Depth of field as heat diffusion with a depth-dependent conductivity avoids leakage across depth
edges: Bertalmío et al. [[18]](#ref-18) (2004), Kass, Lefohn and Owens with a GPU tridiagonal
solver [[19]](#ref-19) (2006), and Kosloff and Barsky for generalized focus surfaces
[[20]](#ref-20) (2007). Diffusion gives a Gaussian-like blur, no bokeh shapes; ZDefocusCImg
prevents the leakage with its slices instead, and keeps the shape of the aperture.

### Multiview, light fields and layered representations

- Lee, Eisemann and Seidel ray-trace a layered depth image from many lens samples, which gives
  partial occlusion close to the accumulation buffer [[26]](#ref-26) (2009), and extend it to lens
  aberrations and focus control [[28]](#ref-28) (2010). Yu, Wang and Yu synthesize and filter a
  light field from an image and its depth [[29]](#ref-29) (2010).
- The Lumigraph introduced the pull-push hole filling [[44]](#ref-44) (1996), and light-field
  refocusing gives correct partial occlusion with real data [[45]](#ref-45) (1996),
  [[47]](#ref-47) (2000), [[48]](#ref-48) (2005).
- Layered depth images keep several surfaces per pixel [[46]](#ref-46) (1998), and Telea's
  fast-marching inpainting [[50]](#ref-50) (2004) is a cheap classical way to fill what a single
  layer lacks. Multiplane images (RGBA planes evenly spaced in inverse depth, composited with
  "over") [[55]](#ref-55) (2018), [[56]](#ref-56) (2019) are exactly the slice structure of
  ZDefocusCImg; Mildenhall et al. also give sampling guidelines for the number of planes in
  disparity. Shih et al. inpaint color and depth behind occluders in a layered depth image
  [[59]](#ref-59) (2020).

### Computational photography: synthetic defocus from depth or stereo

- Bae and Durand magnify the existing defocus of a photograph from an estimated blur map
  [[49]](#ref-49) (2007); ZDefocusCImg adds defocus from a depth map instead of magnifying the
  defocus already in the image.
- Google's Lens Blur computes edge-aware stereo depth in bilateral space [[51]](#ref-51) (2015);
  Portrait Mode on Pixel phones combines person segmentation and dual-pixel depth with a fast
  physically inspired renderer [[54]](#ref-54) (2018). Both show how much depth refinement at edges
  matters (section 16.3).
- Hach et al. (ARRI) render cinematic bokeh on live-action plates with depth and measured lens
  kernels [[52]](#ref-52) (2015): the most production-oriented reference. Yang et al. synthesize
  dynamic depth of field on mobile [[53]](#ref-53) (2016); Zhang et al. render synthetic defocus on
  RGB-D video and choose the focus with a learned look-ahead [[57]](#ref-57) (2019); Busam et al.
  refocus from stereo with depth planes [[58]](#ref-58) (2019).
- Monocular depth estimators [[84]](#ref-84) (2022), [[85]](#ref-85) (2024), [[86]](#ref-86) (2024)
  now make depth available for any plate, but their output is relative inverse depth (unknown scale
  and shift), see section 5.

### Learning-based bokeh

- **End-to-end networks without depth**: the AIM 2019 challenge [[63]](#ref-63), the EBB! dataset
  and PyNET [[64]](#ref-64) (2020), the AIM 2020 challenge [[65]](#ref-65), DMSHN [[66]](#ref-66)
  (2021), the Mobile AI 2022 challenge [[70]](#ref-70), and a vision transformer preprint
  [[83]](#ref-83) (2022); ZDefocusCImg needs a depth input, but no training, and its result is
  deterministic.
- **Networks with depth**: DeepLens (depth estimation, lens blur network and
  super-resolution) [[60]](#ref-60) (2018), DeepFocus for near-eye displays [[61]](#ref-61) (2018),
  dense dynamic filtering [[62]](#ref-62) (2019), defocus and radiance priors [[71]](#ref-71)
  (2023), lens-to-lens transformation [[72]](#ref-72) (2023), [[73]](#ref-73) (2023).
- **Classical plus neural**: Peng et al.'s interactive portrait bokeh system [[67]](#ref-67) (2021);
  the same group's BokehMe renders with a classical scatter driven by disparity (blur = K*(d - d_f),
  the -Direct option of the Math parameter, section 5) and fixes the depth edges with a network
  [[68]](#ref-68) (2022), [[75]](#ref-75) (2025).
- **Layered with inpainting**: MPIB builds a multiplane image from one image and its disparity,
  inpaints the hidden layers, blurs each and composites them [[69]](#ref-69) (2022); Dr.Bokeh is a
  differentiable occlusion-aware layered renderer with background inpainting and explicitly targets
  color bleeding and partial occlusion [[74]](#ref-74) (2024). These are the method of ZDefocusCImg,
  with its hidden-background fill, done with a learned inpainting.
- **Diffusion models** (2023-2026): generative bokeh [[76]](#ref-76) (2023), defocus control in
  text-to-image generation [[77]](#ref-77) (2025), one-step diffusion lens blur with a CoC
  constraint [[78]](#ref-78) (2025), video refocusing [[79]](#ref-79) (2025), controllable
  apertures [[80]](#ref-80) (2025), efficient diffusion bokeh [[81]](#ref-81) (2026), and
  any-to-any bokeh editing [[82]](#ref-82) (2026). They give the most realistic partial occlusion
  today, but they hallucinate content, are not deterministic or tile-able, and their licenses are
  often non-commercial: not suitable for an OFX plug-in, but useful as quality references.

### Where ZDefocusCImg stands

Of these families, ZDefocusCImg takes the layered one. It cuts a single image and its depth into
slices of equal blur, blurs each slice with the kernel of its aperture, and merges the slices
with the "over" operator; with Fill Foreground (on by default), it fills the hidden background
before it merges each slice in front of the focus. It is deterministic, can be computed tile by
tile, and needs nothing but the image and its depth, which is what a compositing plug-in can rely
on. The rest of this document describes it, starting from the thin-lens model of Potmesil and
Chakravarty [[1]](#ref-1) that the classical image-space methods above share.

## 1. The thin-lens model

Every stage of the plug-in computes something that this model defines, so it comes first. A thin
lens of focal length $f$ and aperture diameter $`A = f/F_\#`$ ($`F_\#`$ is the f-number) is focused at
the distance $z_f$: the sensor is at the image distance $\ell_f = f z_f/(z_f - f)$. A point at the
distance $z$ is imaged at $\ell = f z/(z - f)$, and its cone of light cuts the sensor in a disc,
the circle of confusion [[1]](#ref-1) (1981). By similar triangles, its diameter $c$ on the sensor
is

```math
c = A\,\frac{\lvert \ell - \ell_f\rvert}{\ell} = \frac{A f}{z_f - f}\left\lvert 1 - \frac{z_f}{z}\right\rvert .
```

Three consequences shape the plug-in. At infinity the diameter is $c_\infty = A f/(z_f - f)$, so
$`c = c_\infty\,\lvert 1 - z_f/z\rvert`$: the blur is $c_\infty$ times a *normalized defocus*
$\lvert z_f/z - 1\rvert$, which is 0 at the focus plane, 1 at infinity, and grows without bound for
near objects (it is 1 at $z = z_f/2$ and 2 at $z = z_f/3$). Written as
$`c = c_\infty z_f\,\lvert 1/z - 1/z_f\rvert`$, the blur is linear in inverse depth. And for a
rectified stereo pair of baseline $b$ and focal length $f_{px}$ in pixels, the disparity is
$d = b f_{px}/z$, so the blur in pixels is about $`(A/b)\,\lvert d - d_f\rvert`$: linear in
disparity, with no need to know the distance, which is why synthetic defocus from stereo or
dual-pixel data works directly in disparity [[51]](#ref-51) (2015), [[54]](#ref-54) (2018).

The sign of $z_f/z - 1$ tells whether the point is in front of the focus plane (positive) or
behind it (negative). The plug-in keeps this sign all along: it decides the order of the slices,
and so which pixels occlude which.

`Size` is a radius: half of $c_\infty$, in pixels. A radius is the distance from the center of a
point's blur to its edge, the natural unit of a circle of confusion, and it does not depend on
the rounding of an odd or even kernel width. For example, a 50 mm lens at f/2 focused at 2 m, on
a sensor 36 mm wide imaged on 1920 pixels, has $c_\infty = 2500/(2\cdot 1950)$ mm, that is 34
pixels, so `Size` is 17. Since only the ratio $z_f/z$ matters, the depth map can be in any unit,
as long as the focus and the depth of field are in the same unit. Two caveats follow from the
same formula: for a fixed lens, $c_\infty$ is about proportional to $1/z_f$, so animating the
focus with a constant `Size` is not a focus pull at a fixed aperture; and the physical blur
$`K\,\lvert 1/z - 1/z_f\rvert`$, with $K$ in pixel-depth units, is the Direct math of section 5.

The model has the usual limits of post-process depth of field [[1]](#ref-1) (1981), [[12]](#ref-12)
(2003): no vignetting or cat's-eye bokeh, no aberrations, no focus breathing, no diffraction, and
the same kernel everywhere in the image. A real lens also flips the aperture image between the
front and the back of the focus plane, which only shows with asymmetric apertures; the plug-in uses
the same orientation on both sides.

## 2. The pipeline

With the model in place, the render can be read as a sequence of stages, each one turning the
output of the previous one into something closer to the final image. The flowchart below shows
them as [`renderResult()`](CImgZDefocus.cpp#L1593-L1667) runs them; the setup outputs branch
off before the defocus, in [`render()`](CImgZDefocus.cpp#L1534-L1591).

```mermaid
flowchart TD
    A["render(): fetch and check the Output, Source and Depth images"] --> B{Output}
    B -- "Filter Shape Setup" --> FS["renderFilterShape(): the kernel of the largest blur"]
    B -- "Focal Plane / Layer Setup" --> SU["renderSetup(): the blur or the level of each pixel"]
    B -- Result --> C["setup: kernel levels, aperture, blur model, mask and mix (section 3)"]
    C --> D["processed region: the render window padded by Maximum Size (section 3)"]
    D --> E["load the Source, premultiplied, edges repeated (section 4)"]
    E --> F["slice coordinate of each pixel: blur radius, then kernel level (sections 5 and 6)"]
    F --> G["Gamma Correction, then Bloom (section 7)"]
    G --> H["slice bounding boxes (section 6)"]
    H --> I["for each slice, far to near: build, blur, fill, merge (section 8)"]
    I --> J["output: divide by the coverage, inverse gamma, unpremultiply, mix (section 9)"]
```

The stages before the slice loop work on whole images and are cheap; the slice loop does almost
all the work, one blur per non-empty slice. The rest of this document follows the boxes of the
Result branch from top to bottom.

## 3. The render setup

The first stage reads the parameters and decides how the render will be done; nothing is
computed on pixels yet, but every later stage depends on its choices.

The kernel levels come from [`getLevels()`](CImgZDefocus.cpp#L1204-L1214): with Automatic
Layer Spacing, from Maximum Size alone, and without it from Depth Layers and Layer Curve
(section 6 gives the formula). The aperture comes from
[`getAperture()`](CImgZDefocus.cpp#L1499-L1523). Draft renders and renders at a reduced
render scale (proxy) always use the Gaussian, which is the cheapest aperture and the one that
depends least on the exact kernel size. Otherwise, Filter Type Disc gives the Gaussian at Filter
Shape 0, the disc at 1 and their blend in between
([`discAperture()`](CImgZDefocus.cpp#L1238-L1246)); Bladed gives the polygonal iris; and
Image gives the kernel of the Filter input
([`getImageFilter()`](CImgZDefocus.cpp#L1179-L1188)), or the Disc if the Filter input is
not connected, empty, or zero everywhere in its Filter Channel.

The blur model ([`getBlurModel()`](CImgZDefocus.cpp#L1224-L1236)) gathers the Math, the
focus, the Depth of Field and `Size`. The focus is Focus Plane (C), or, with Use Focus Point, the
Depth value at the Focal Point, read at render time from the Depth image
([`getFocusValue()`](CImgZDefocus.cpp#L1155-L1177)); if that pixel is not available or is
NaN, Focus Plane (C) is used. The Mask image and Mix give the
[`OutputMix`](../CImgAperture.h#L1374-L1405) that the last stage applies.

The last choice is the processed region. A rendered pixel receives light from every pixel within
the largest kernel radius around it, so the region to process is the render window (within the
Source bounds) padded by the blur padding of Maximum Size: $\lceil r\rceil + 1$ pixels for a
radius $r$ in pixels ([`blurPadding()`](../CImgAperture.h#L74-L81),
[`renderPadding()`](../CImgAperture.h#L102-L114)). [`getRegionsOfInterest()`](CImgZDefocus.cpp#L1719-L1767)
asks the host for the same padding, converted to canonical coordinates, and also for the Focal
Point pixel of the Depth input and, with the Image filter, for the whole Filter image.

Blur sizes are in canonical coordinates. A canonical radius $r$ is $`r\,s_y`$ pixels along y and
$`r\,s_x/p`$ along x, with $(s_x, s_y)$ the render scale and $p$ the pixel aspect ratio
([`pixelRadius()`](../CImgAperture.h#L91-L100)), so that on non-square pixels the bokeh is a circle on the
displayed image and an ellipse in pixels.

## 4. Loading the Source

The slices are cut out of the Source and blurred, and both operations need the Source in a form
where blurring is meaningful, which is what this stage provides.

[`loadPremultiplied()`](../CImgAperture.h#L1324-L1354) copies the processed region of the Source into a
planar float image, premultiplied: an unpremultiplied RGBA Source has its colours multiplied by
its alpha, since blurring unpremultiplied colours would give the transparent pixels' colours as
much weight as the opaque ones (an alpha below 0 counts as 0, as in the other plug-ins).
Outside of the Source, the pixels repeat the nearest edge pixel
of its region of definition ([`clampToBounds()`](../CImgAperture.h#L1285-L1293),
[`sourceEdges()`](../CImgAperture.h#L1295-L1304)). These edge-repeat boundary conditions keep the image edges
from darkening (with zeros outside) or from brightening, and the same repeat applies to the
depth (next section), so that a slice that reaches the edge keeps its full mask there and the
farther slices do not show through it. The pixels that the host did not provide are zero.

## 5. From depth to blur radius

The loaded image tells what to blur; this stage tells by how much. [`BlurModel`](CImgZDefocus.cpp#L415-L534)
turns the Depth value $v$ of each pixel into a signed blur radius $b$, following section 1, and
[`sliceCoordinates()`](CImgZDefocus.cpp#L757-L778) applies it to every pixel of the processed region,
with the same edge repeat as the Source. The Depth value is the Depth Channel of the Depth input
(R, G, B, A or the Rec. 709 luminance; a single-channel Depth always gives its channel), and a
pixel without depth has the value 0.

Each Math is a depth map, a disparity map, or a direct blur, possibly negated. With $C$ the
focus, the model computes a transformed value $w = \sigma v + o$ (the scale $\sigma$ is $\pm 1$)
and a focus $w_f$, then the signed normalized defocus $s$:

| Math | $w$ | $w_f$ | signed defocus $s$ |
|---|---|---|---|
| Direct | $-v + C$ | | $w$ (larger values are farther) |
| -Direct | $v - C$ | | $w$ (larger values are nearer) |
| Depth | $v$ | $C$ | $w_f/w - 1$ |
| -Depth | $-v$ | $\lvert C\rvert$ | $w_f/w - 1$ |
| Far = 0 | $v$ | $C$ | $w/w_f - 1$ |
| Far = -0 | $-v$ | $\lvert C\rvert$ | $w/w_f - 1$ |
| Far = 1 | $1 - v$ | $1 - C$ | $w/w_f - 1$ |
| Far = -1 | $1 + v$ | $1 - \lvert C\rvert$ | $w/w_f - 1$ |

For the depth and disparity maths, the ratio $w_f/w$ (or $w/w_f$) is replaced by 0 when it is
not positive or is NaN: a depth or a disparity at or below zero, and a NaN value, are at
infinity, so Far = 1 has its far plane ($v = 1$) at infinity and Far = -1 has it at $v = -1$. In
the negated maths, $\lvert C\rvert$ is the value of $\lvert Z\rvert$ in focus, so the focus can be
given with either sign. The blur radius is then

```math
b = \mathrm{sign}(s)\;\mathrm{Size}\cdot\max\!\left(0,\ \lvert s\rvert - \frac{\mathrm{dof}}{2}\right),
```

with dof the Depth of Field ([`BlurModel::blurRadius()`](CImgZDefocus.cpp#L502-L515)). For Depth and
Far = 0 with no depth of field, this is the thin-lens formula
$\mathrm{Size}\cdot\lvert 1 - z_f/z\rvert$, and `Size` is the blur at infinity, whatever the
focus. The Depth of Field is a dead zone: it subtracts from the defocus and never adds blur, so
the blur stays continuous and monotonic in depth. For the depth and disparity maths it is in
units of normalized defocus, so the in-focus range is $[w_f(1 - \mathrm{dof}/2),\ w_f(1 + \mathrm{dof}/2)]$
 in inverse depth, symmetric in inverse depth as the physical depth of field is;
for Direct and -Direct it is in the units of the Depth input.

Direct and -Direct give the same blur radius, $\mathrm{Size}\cdot\lvert v - C\rvert$, and only
differ by the order of the slices. -Direct also fits disparity maps that have an unknown offset,
such as stereo disparities relative to a convergence plane or the affine-invariant inverse depth of
monocular estimators [[84]](#ref-84) (2022), [[85]](#ref-85) (2024): $d/d_f - 1$ is wrong for them,
but $\mathrm{Size}\cdot\lvert d - d_f\rvert$ is exact whatever the offset. A NaN value is in focus
for Direct and -Direct. With a focus of 0, a depth map is blurred by `Size` everywhere (the ratio
is 0), and a disparity map by Maximum Size wherever its value is above 0 (the ratio is infinite),
and by `Size` at a disparity of 0.

## 6. Kernel levels and slices

The blur radius of the previous stage is continuous; blurring every pixel with its own kernel
would be both slow and wrong at depth edges, so this stage quantizes it. The radii from 0 to
Maximum Size go in steps, the kernel levels ([`KernelLevels`](CImgZDefocus.cpp#L298-L389)), and every
pixel of a level gets the same kernel.

Let $m$ be Maximum Size, $r_0 = 10/23$ the smallest blurred radius, $M = m - r_0$, $N$ the
number of levels on each side of the focus and $c$ the Layer Curve clamped to $[-1, 1]$ (the param has no hard range). The radius at
the position $u \in [0, 1]$ is

```math
R(u) = \begin{cases}
(1 - c)\,M u + c\left(r_0 + M\,\max(0, u - r_0/M)^2\right) & c \ge 0,
\\ (1 + c)\,M u - c\left(r_0 + M\sqrt{\max(0, u - r_0/M)}\right) & c < 0.
\end{cases}
```

The step boundaries are $R(k/(N + 1/2))$ for $k = 1, \dots, N$; the level of a blur radius
$\lvert b\rvert$ (clamped to $m$) is the number of boundaries at or below it, and the kernel of
level $k \lt N$ is the middle of its step,
$\tfrac12\left(R(\tfrac{k}{N + 1/2}) + R(\tfrac{k + 1}{N + 1/2})\right)$, while level $N$ has the radius $R(1)$. With Automatic Layer Spacing,
$N = \min(\lceil 2m\rceil, 50)$ and $c = 1$: the boundaries are evenly spaced in
$\sqrt{r - r_0}$, which makes the steps finer for small blurs, where the eye sees them best, and
the last level has the radius $r_0 + (M - r_0)^2/M$, about $m - 0.87$. Without it, $N$ is Depth
Layers (at most 256) and $c$ is Layer Curve: 0 spaces the steps evenly in radius, and -1 evenly in
$(r - r_0)^2$, which concentrates them near Maximum Size.

The figure below plots the kernel radius that a pixel gets as a function of its blur radius, at
Maximum Size 10, for the automatic spacing and for 10 layers at curves 0 and -1.

![The kernel radius of a pixel as a function of its blur radius, for three layer spacings](doc/layer_spacing.png)

Each curve is a staircase under the dashed diagonal: within a step, all the pixels get the kernel
of the middle of the step. The automatic spacing (blue) has its smallest steps near the focus,
where the radius is below 1, and its last level, reached at Maximum Size, stops at 9.15. Curve 0
(orange) has steps of equal width, and curve -1 (green) has wide steps near the focus, so that
its level 0 has a radius of 1.5.

Level 0 needs a rule of its own ([`levelBlurRadius()`](CImgZDefocus.cpp#L404-L413),
[`kLevel0MaxRadius`](CImgZDefocus.cpp#L391-L402)). When its radius is at most 1 canonical pixel, it is
not blurred at all: a Disc or Gaussian kernel of that radius covers only the pixel itself (the
disc's edge, half a pixel inside the radius, stays within the pixel, and the Gaussian is
truncated at $\lfloor r\rfloor = 0$), and blurring it would leave its pixels sharp next to the
softened in-focus pixels. With the automatic spacing, level 0 always has a radius of at most 0.62 (at Maximum Size
1000).
A level 0 above 1, with few layers or a Layer Curve below 1, is blurred like any other level.

The slice coordinate of a pixel ([`BlurModel::sliceCoordinate()`](CImgZDefocus.cpp#L490-L500)) is then its
level with the sign of its blur: negative behind the focus, positive in front of it, 0 for a
pixel exactly in focus (a blur of 0), and $\pm\tfrac12$ for the other pixels of level 0. Its
slice is the integer part of this coordinate ([`sliceOf()`](CImgZDefocus.cpp#L545-L550)), and a pixel is in
exactly one slice ([`sliceWeight()`](CImgZDefocus.cpp#L552-L558)); the half values only tell the in-focus
pixels ([`isInFocus()`](CImgZDefocus.cpp#L536-L543)) from the other pixels of slice 0, which section 8.6
treats differently. Last, [`sliceBoxes()`](CImgZDefocus.cpp#L780-L793) records the bounding box of the
pixels of each slice, so that the slice loop can skip the empty slices and process each one only
where it has pixels.

## 7. Gamma Correction and Bloom

Before any blur, two optional stages change the Source so that the highlights show the shape of
the aperture: on a display-referred image, a bright light is clipped near 1 and, once blurred,
it would only give a dull disc.

Gamma Correction ([`applyGammaCorrection()`](CImgZDefocus.cpp#L815-L830)) blurs the image in a
linear light space: before the blur, the RGB values in $(0, 1)$ are raised to the power 2.2 and
the negative values, which have no light, become 0; after the blur, the output stage raises the
values in $(0, 1)$ to the power $1/2.2$. The values above 1 are left as they are, since they
already are light.

Bloom ([`applyBloom()`](CImgZDefocus.cpp#L832-L863)) boosts the highlights that will be blurred: an
out-of-focus pixel whose Rec. 709 luminance $0.2126R + 0.7152G + 0.0722B$ (after the gamma
correction) is above Bloom Threshold has its RGB multiplied by the factor of its level
([`bloomFactors()`](CImgZDefocus.cpp#L795-L813)),

```math
g_k = 1 + (\mathrm{Bloom\ Gain} - 1)\,\frac{R_k}{m},
```

with $R_k$ the kernel radius of its level (0 for an unblurred level 0) and $m$ the Maximum Size,
as in the reference's renders. The boost grows with the blur, and the pixels that the defocus
does not blur keep their values, since boosting them would only brighten a sharp pixel. The last
level, whose radius is $m - 2r_0 + r_0^2/M$ (section 6), about $m - 0.87$ at a large Maximum
Size, gets nearly the full gain there, but less at a small one: $91.5\%$ of $\mathrm{Bloom\ Gain}
- 1$ at Maximum Size 10, $63\%$ at 2. The figure below shows the boost at Maximum Size 10 and Bloom Gain 4.

![The Bloom boost of a highlight as a function of its blur radius](doc/bloom_gain.png)

The boost follows the staircase of the kernel levels: it is 1 up to the blur radius $r_0$, where
level 0 ends, then climbs with each level and reaches 3.7 on the last level, from a blur of 8.7
on.

## 8. Processing the slices

Everything so far prepared the slices; this stage does the defocus itself, and almost all the
work of a render. [`defocusSlices()`](CImgZDefocus.cpp#L1466-L1497) visits the slices from the farthest
($k = -N$, the most blurred background) to the nearest ($k = +N$), skips the empty ones, and calls
[`blurAndMergeSlice()`](CImgZDefocus.cpp#L936-L987) on each. Far to near is the order of the "over"
operator: each slice is merged over the slices behind it, so the nearer ones occlude the farther
ones. The flowchart below shows what happens to one slice; the subsections take its steps in
order.

```mermaid
flowchart TD
    S["slice k, its bounding box, its kernel radii (8.1)"] --> U{"k = 0 and level 0 not blurred?"}
    U -- yes --> UB["the pixels of slice 0, softened by Blur Inside if on (8.6)"] --> M0["merge over the result (8.5)"]
    U -- no --> C["crop: the box grown by the kernel radius, twice with the fill (8.2)"]
    C --> L["layer: the slice colour and mask, and with the fill the background behind it (8.2)"]
    L --> B["blur all its channels with the aperture, direct or FFT (8.3, 8.4)"]
    B --> F{"Fill Foreground and k > 0?"}
    F -- yes --> FH["fill the hidden background into the result (8.5)"] --> M["merge the slice over the result (8.5)"]
    F -- no --> M
    M --> Z{"k = 0?"}
    Z -- yes --> IF["the in-focus pixels, softened by Blur Inside if on, merged over (8.6)"]
    Z -- no --> E["next slice"]
    IF --> E
```

The two branches for slice 0 exist because slice 0 holds two kinds of pixels that the defocus
does not blur in the same way: the in-focus pixels, which never get a defocus kernel, and the
other pixels of level 0, which get its kernel only when level 0 is blurred.

### 8.1 The kernel radii of a slice

The kernel of slice $k$ has the radius $R_{\lvert k\rvert}$ of its level (section 6), converted to
pixels ([`slicePixelRadius()`](CImgZDefocus.cpp#L1449-L1464)): $`r_x = R\,s_x/p`$ and $`r_y = R\,s_y`$ with
the render scale and the pixel aspect ratio of section 3, then shrunk along one axis by Aspect
Ratio $\eta$ ([`aspectRadius()`](CImgZDefocus.cpp#L1248-L1262)), $r_x \leftarrow r_x\min(1, \eta)$ and
$r_y \leftarrow r_y\min(1, 1/\eta)$, so that the larger dimension of the kernel stays twice the
blur radius. $\eta$ is clamped to $[0.01, 100]$ first, so that 0 or less gives a vertical line,
as in DefocusCImg, and NaN is 1. The Image filter is the exception: the Filter image has the Source's pixels, so it
keeps its shape in pixels, and its radius is the same number of pixels along x and y,
$`R\,s_x = R\,s_y`$ at a uniform render scale, whatever the pixel aspect ratio and Aspect Ratio.

### 8.2 The slice layer

A slice is blurred only where it can contribute: its bounding box grown by the blur padding of
its kernel on each side, within the processed region
([`growWithinProcessed()`](CImgZDefocus.cpp#L881-L892)). Small slices are cheap this way, and on a
depth gradient each slice is a strip.

Within this crop, [`setSliceLayer()`](CImgZDefocus.cpp#L915-L934) builds a layer image whose channels
are laid out by [`LayerChannels`](CImgZDefocus.cpp#L652-L664). Its first $n_c$ channels (the Source
channels) hold the premultiplied Source times the slice weight of each pixel, and the next one
holds the weight itself, the slice mask $M_k$ ([`setWeightedImage()`](CImgZDefocus.cpp#L574-L597)).
The in-focus pixels are left out of slice 0 here; section 8.6 merges them separately.

For a slice in front of the focus ($k \gt 0$) with Fill Foreground on, the layer has $n_c + 1$ more
channels: the premultiplied Source behind the slice and its mask, with the weight of
[`behindWeight()`](CImgZDefocus.cpp#L560-L572), which is 1 for the pixels behind slice $k$ (slice
$j \lt k$) that are not blurrier than it ($\lvert j\rvert \le k$). The blurrier pixels are left
out because they would be blurred here with the smaller kernel of slice $k$ and show as sharp
texture around the blurred foreground. This background is blurred from the pixels around the
slice, so the crop is grown by twice the kernel padding. Both halves of the layer go through the
same blur, so the fill costs no extra blur call.

### 8.3 The apertures

The aperture is the kernel of the blur, and so the shape of the bokeh.
[`apertureBlur()`](../CImgAperture.h#L1222-L1275) blurs all the channels of the layer with it, in place,
with zero boundary conditions outside of the crop: the processed region already contains the
kernel of every rendered pixel, so only the pixels that are processed but not rendered read
these zeros. Each aperture is a true convolution (the kernel is mirrored, as the FFT product
mirrors it), which is the right operation for a point spread function. In what follows,
$(r_x, r_y)$ are the kernel radii in pixels of section 8.1.

**The Gaussian** ([`gaussianBlur()`](../CImgAperture.h#L222-L233)) has the standard deviation $r/\sqrt8$
along each axis, truncated to $\lvert dx\rvert \le \lfloor r_x\rfloor$ and
$\lvert dy\rvert \le \lfloor r_y\rfloor$ ([`truncatedGaussianBlur()`](../CImgAperture.h#L178-L220)). With this
standard deviation, the Gaussian at the radius is $e^{-4}$, 1.8 % of its peak, so the truncation
gives it the support of the disc, and an exact tile, while changing it little. It is separable,
and spreads less than the disc (0.72 to 0.76 times its standard deviation), so draft and proxy
renders, which always use it, look slightly sharper than a Disc render.

**The Disc** ([`discBlur()`](../CImgAperture.h#L651-L677)) is an exact antialiased ellipse. Its edge is the
ellipse of radii $`(e_x, e_y) = (r_x, r_y)\,(e - 1/2)/e`$, with $e = \max(r_x, r_y)$: half a
pixel inside the blur radius along the larger axis ([`kDiscEdgeInset`](../CImgAperture.h#L235-L321)),
so that along that axis the kernel pixels, those that the ellipse covers even partly, are the
pixels whose centers are within the blur radius, and the kernel fits the blur padding. Each
kernel pixel weighs the area of the pixel square inside the ellipse
([`discWeight()`](../CImgAperture.h#L381-L395), [`ellipseCoverage()`](../CImgAperture.h#L361-L379)): scaled along
x, the ellipse is a circle, and the area of a circle within a rectangle is a sum of four corner
areas ([`discCornerArea()`](../CImgAperture.h#L349-L359)), each an exact integral of
$\sqrt{R^2 - u^2}$ ([`discQuadrantArea()`](../CImgAperture.h#L323-L347)). The figure below shows two
rows of the Disc kernel of blur radius 4.3, whose edge is the circle of radius 3.8.

![The weights of two rows of the Disc kernel of radius 4.3](doc/disc_coverage.png)

On the center row (blue), the pixels up to $\lvert dx\rvert = 3$ are inside the circle and weigh
1, the pixel at 4 is cut by the edge (dashed) and weighs the 0.29 of its area that is inside, and
the pixel at 5 is outside. On the row $dy = 3$ (orange), closer to the top of the circle, the edge
crosses two pixels, which get 0.71 and 0.07. A disc whose edge moves by a fraction of a pixel
changes its weights by the same fraction of a pixel's area, so the Disc's size follows the blur
radius continuously.

The weights of each kernel row decrease away from its center, so the row is a sum of nested
centered boxes: a box of half-width $j$ with the weight $w(j) - w(j + 1)$
([`boxRowKernel()`](../CImgAperture.h#L471-L503)). The inside of the ellipse, where the weights are 1, is
a single box per row, and each edge pixel adds one. A box costs one difference of the prefix
sums of its row ([`boxRowConvolve()`](../CImgAperture.h#L509-L610)), so a pixel costs about one lookup
per row and per edge pixel: the cost grows with the radius, not with the kernel area.
It sums each output row box by box along the row, and the rows in parallel (OpenMP): each pixel
adds the same terms in the same order whatever the number of threads, so the result does not
depend on it.
[`boxRowBlur()`](../CImgAperture.h#L612-L649) normalizes the kernel by the sum of its weights and picks
between this direct convolution and the FFT (section 8.4).

**The blend** of the two, for a Filter Shape $\phi$ in $(0, 1)$
([`blendBlur()`](../CImgAperture.h#L952-L974), [`blendWeight()`](../CImgAperture.h#L938-L950)), is flat up to $\phi$
times the radius and falls off as the Gaussian beyond it: with $d$ the distance to the center in
units of the radius and $t = (d - \phi)/(1 - \phi)$, the weight is 1 for $t \le 0$ and
$e^{-4t^2}$ beyond, truncated as the Gaussian. At $\phi = 0$ this is the Gaussian aperture, and
a Filter Shape above 1 is the Disc of 1.

**The Bladed filter** ([`BladedFilter`](../CImgAperture.h#L976-L1178), [`bladedBlur()`](../CImgAperture.h#L1180-L1220))
is a polygonal iris. In units of the radius of its corners, it has Blades corners on the unit
circle, the first at the angle Rotation (counter-clockwise, 0 to the right), and each side is
$(1 - \rho)$ times the straight side plus $\rho$ times the arc of the unit circle between its
ends, with $\rho$ the Roundness: 0 gives a polygon, 1 a circle, negative values concave
sides, and values above 1 sides that bulge out of the circle (the blend extends to any value).
The sides curve inwards at most until the edge leaves the corners along the radius, so
that the edge stays star-shaped (Roundness stops at -0.705 at 3 blades, at -3.11 at 5); at 2 blades, a negative
Roundness gives the same lens as a positive one. Along each ray from the center, at the fraction
$p$ of the distance to the edge, the filter is Inner Brightness up to $\min$(Inner Size, Inner
Feather), 1 beyond $\max$(Inner Size, Inner Feather), and linear in between. Inner Brightness
may be any value (above 1, the inner polygon is brighter than the edge; below 0, it subtracts light,
and a filter whose sum is negative is still normalized by its sum, so that near a sum of 0, at an
Inner Brightness of about -0.23 at the defaults, the normalized weights grow without bound and
change sign through it, as in the reference host; a sum whose magnitude is at most $10^{-6}$ times
the sum of the magnitudes counts as 0, and leaves the layer unblurred; beyond $10^{30}$ in
magnitude, it is $\pm 10^{30}$), an Inner Size above 1 ends the ramp beyond the edge, and an Inner
Size below 0 is 0. With Inner Size and Inner Feather both at 1 or more, the inner polygon fills the
edge, and the normalized filter is the uniform polygon whatever the Inner Brightness, 0 included
(the limit as Inner Brightness goes to 0, rather than a filter of no area). Catadioptric cuts a
round hole of radius Catadioptric Size, from 0 to 1. For a blur radius $r$, the corners are at
$r + 1$ pixel, so the size follows the blur radius continuously, and the pixels within a pixel of
an edge are averaged over $8\times 8$ samples. A filter with no area (2 blades at Roundness 0, or a
hole that covers everything) keeps a line half a pixel thick, or the tips of its corners, half a
pixel deep. Within the last pixel of the edge's largest radius, the hole grows at half the rate
of Catadioptric Size ([`holeRadius()`](../CImgAperture.h#L1079-L1089)), so that it reaches that
half-pixel depth at a Catadioptric Size of 1 and the tips keep thinning all the way there.

**The Image filter** ([`ImageFilter`](../CImgAperture.h#L787-L799), [`imageBlur()`](../CImgAperture.h#L906-L936)) is
the Filter Channel of the Filter input within its region of definition, centered on its center.
For a kernel radius $r$, [`resizeImageKernel()`](../CImgAperture.h#L855-L904) scales the Filter so
that its larger dimension spans $2r$ pixels (the other in proportion), puts its center on the
kernel center, and resamples it with Image Filter ([`resampleWeights()`](../CImgAperture.h#L801-L833)),
widened by the ratio when the kernel is smaller than the Filter so that every Filter pixel
counts; Clamp Image Filter then sets the negative values to 0. The kernel stays within the blur
padding. With Use Input Channels, each colour channel of the Source is blurred with the same
channel of the Filter, and the masks with the Filter Channel.

### 8.4 Direct convolution or FFT

Each aperture can blur directly or with an FFT of the same kernel, and the choice only changes
the cost, so it is made by a cost model ([`convolutionCost()`](../CImgAperture.h#L152-L162)). A direct
convolution costs $T$ taps per pixel of the image, $`T\,WH`$ in all, with $W\times H$ the size of
the layer. An FFT convolution of the image zero-padded by the kernel costs
$`\kappa\,F`$, with $\kappa = 100$ ([`kFFTCost`](../CImgAperture.h#L66-L68), measured with pocketfft on
1920x1080 frames) and $F$ the area of the padded FFT image, each side rounded up to a fast FFT
size (`cimgFFTSize()` in [CImgFFTConvolve.h](../CImgFFTConvolve.h): the smallest 5-smooth number
at least as large). The flowchart shows the choice for each aperture.

```mermaid
flowchart TD
    K["aperture of the slice"] --> G{"Gaussian?"}
    G -- yes --> TG["T = width + height of its two 1D kernels"]
    G -- no --> DI{"Disc?"}
    DI -- yes --> TD["T = 2 x the number of boxes of all its rows"]
    DI -- no --> TK["T = the number of kernel pixels (blend, Bladed, Image)"]
    TG --> CMP{"T x W x H > 100 x F ?"}
    TD --> CMP
    TK --> CMP
    CMP -- yes --> FFT["FFT of the same 2D kernel (cimgConvolveFFT)"]
    CMP -- no --> DIR["direct: two 1D passes, prefix-sum boxes, or CImg convolve()"]
```

The Gaussian's direct cost is that of its two 1D passes, so it switches to the FFT for radii
above about 25 pixels on a 1920x1080 frame. The Disc's direct cost is two taps per box (the two
prefix sums of its difference), and the 2D kernels of the blend, the Bladed and the Image filters
cost one tap per kernel pixel. Both paths give the same result up to rounding, and the FFT's
ringing, which can make a blurred mask slightly negative, is clamped when the slice is merged.

### 8.5 Filling the hidden background, and the merge

Once the slice is blurred, it is merged over the result, but a blurred foreground raises a problem
that this subsection solves first. A blurred foreground object should be semi-transparent near its
edges and show the background behind it, which a single image does not contain: the background
slice has a hole where the foreground is. Without a fill, inside the silhouette the background
contributes nothing, the coverage there is the foreground's blurred mask $a \lt 1$, and the final
division by the coverage gives the pure foreground colour; just outside, the pixel is
$aF + (1 - a)B$. With $a \approx 1/2$ on both sides of the silhouette, the output jumps from $F$ to
$(F + B)/2$: the blurred foreground has a hard inner edge, the "partial occlusion" problem of
layered methods [[13]](#ref-13) (2003), [[15]](#ref-15) (2005), [[26]](#ref-26) (2009),
[[31]](#ref-31) (2012), [[69]](#ref-69) (2022).

With Fill Foreground, [`fillHiddenBackground()`](CImgZDefocus.cpp#L696-L733) fills it before the
merge. Let $\alpha$ be the coverage of the result at a pixel, $a$ the blurred slice mask, and
$\beta$ and $B_\beta$ the blurred mask and premultiplied colour of the background behind the
slice (section 8.2). Where $\alpha \lt 1$ and $a$ is above a tenth of the mask of a single pixel,
$0.1/\max(1, \pi r_x r_y)$ ([`kFillMinPixelMask`](CImgZDefocus.cpp#L282-L284)), the uncovered part
$1 - \alpha$ of the result gets the estimate $B_\beta/\beta$ of the hidden background, in the
proportion $\min(1, \beta/(1 - a))$ of the part of the kernel that is not the slice:

```math
\text{result} \mathrel{+}= \frac{1 - \alpha}{\max(\beta,\ 1 - a)}\,B_\beta,\qquad
\alpha \mathrel{+}= (1 - \alpha)\,\min\!\left(1,\ \frac{\beta}{1 - a}\right).
```

The fill is partial where the background around is only partly known, and the final division by
the coverage fills the rest with the visible background, as without the fill. The same proportion
keeps the estimate bounded where its weight is small. The foreground is then merged over a full
background and fades out on both sides of its silhouette; on a 20-pixel disc blur, the largest
step between adjacent pixels of the profile goes from 0.53 to 0.065 of the
foreground-to-background difference, the slope of the blur itself.

[`mergeOver()`](CImgZDefocus.cpp#L735-L755) then merges the blurred slice with the Porter-Duff "over"
[[5]](#ref-5) (1984): with $a$ the blurred mask clamped to $[0, 1]$ and $L$ the blurred
premultiplied colour of the slice,

```math
\text{result} \leftarrow L + (1 - a)\,\text{result},\qquad \alpha \leftarrow a + (1 - a)\,\alpha .
```

The coverage $\alpha$, in the last channel of the result, is what the output divides by: where a
far slice has a hole (the pixels of a nearer slice), its blurred colour and its blurred mask are
both attenuated, and their ratio is the average colour of the visible part of the slice. This is a
normalized convolution [[6]](#ref-6) (1993) of the far slice, at the size of its own blur, and it
is why the in-focus foreground objects have no dark halo around them.

### 8.6 Blur Inside and the unblurred pixels

The last step of a slice concerns only slice 0, and it closes the loop. The pixels that the
defocus does not blur are the in-focus pixels and, when level 0 is not blurred, all the other
pixels of level 0 too. [`mergeUnblurredPixels()`](CImgZDefocus.cpp#L894-L913) merges them as a
separate layer: as they are, or with Blur Inside, softened by the $3\times 3$ separable binomial
kernel $[1/8, 3/4, 1/8]$ ([`insideBlur()`](CImgZDefocus.cpp#L613-L630), [`kInsideSide`](CImgZDefocus.cpp#L599-L610)),
a variance of $1/4$ and so a standard deviation of half a pixel, the smallest blur that softens
one-pixel edges. At a reduced render scale, it is a Gaussian of the same standard deviation in
full-resolution pixels. With Blur Inside on (the default), no pixel near the focus is sharper
than the pixels in focus, so the sharpness stays monotonic in depth.

The unblurred pixels are blurred among themselves, by a normalized convolution
([`insideBlurWithinMask()`](CImgZDefocus.cpp#L666-L694)): the colours of the layer are blurred
with its mask, divided by the blurred mask, and every pixel keeps its own mask. A pixel then takes
in only the unblurred pixels around it, and the edge of the unblurred region keeps its coverage.
Blurring the layer as it is would make the edge pixels a mix of their colour and of what lies
behind them, through the merge, in the proportion of the kernel that falls outside the region,
$1/8$ for a straight edge: an in-focus object in front of a bright background would glow at its
edge. On a dark edge at 0.07 in front of a background at 4.0, the edge pixel would render 0.31,
and the background pixel next to it 3.17; both keep their values. Inside the region, where
the blurred mask is 1, the result is the kernel's.

When level 0 is not blurred, the whole of slice 0 takes this path instead of the defocus kernel,
in a crop grown by one pixel for the Blur Inside kernel. When it is blurred, its out-of-focus
pixels get the level-0 kernel as any slice, and its in-focus pixels are merged after them,
over the blurred slice 0.

### 8.7 DefocusCImg: the span disc, the row step and Full Precision

DefocusCImg, the lens blur without depth, blurs the whole image with one kernel and no slices,
through the same apertures of [CImgAperture.h](../CImgAperture.h), the same loading of the
Source (section 4) and the same output (section 9). Three variants of these apertures are its
own, and ZDefocusCImg never uses them: each one is a defaulted argument that keeps
ZDefocusCImg's behaviour.

**The span disc** ([`spanDiscBlur()`](../CImgAperture.h#L692-L715), [`spanDiscWeight()`](../CImgAperture.h#L397-L417))
is DefocusCImg's Disc at Filter Shape 1. It is the ellipse of radii $(r_x, r_y)$ whose four
quarters are pulled one pixel apart along both axes, so that a radius of 1 gives a $3\times 3$
box and the kernel is $2\lceil r\rceil + 1$ pixels wide. Each row is a span whose end pixel has
the fraction of it that the span covers, and the last row has the fraction of it that the
disc covers:

```math
w(d_x, d_y) = \min\bigl(1, \max(0, h(d_y) - (|d_x| - 1))\bigr)\,
\min\bigl(1, \max(0, r_y - (|d_y| - 1))\bigr),
\qquad
h(d_y) = r_x \sqrt{1 - \left(\frac{\max(0, |d_y| - 1)}{r_y}\right)^2}.
```

Its rows are sums of nested boxes, as the Disc's (section 8.3), so it goes through the same
prefix sums ([`boxRowBlur()`](../CImgAperture.h#L612-L649) with `eDiscEdgeSpan`), and the same
handling of the NaN and infinite pixels (section 12).

**The row step** is DefocusCImg's Quality, for the span disc only. From a vertical radius of
twice Quality on, the blur uses one row of the Source in $n = \lfloor r_y/\text{Quality}\rfloor$,
the rows whose absolute $y$ is a multiple of $n$, so that a tile gives the same pixels as a full
render. DefocusCImg zeroes the other rows of the Source and of the coverage channel before the
blur, and [`boxRowConvolve()`](../CImgAperture.h#L509-L610) skips them, which divides its cost by
$n$; the output, divided by the coverage (section 9), is normalized by the weights of the rows
that each pixel uses, and a constant image stays constant. The other apertures blur every row,
since they would not skip the zeroed rows, and with Use Input Channels the coverage, blurred
with the Filter Channel's kernel, would not weigh the sampled rows as each channel's kernel does.

**Full Precision** (DefocusCImg's Method) never uses the FFT, whose round-off leaves values of
the order of $10^{-7}$ times the image values where the blur is zero: every aperture convolves
directly, whatever the cost model of section 8.4 says. This also holds on an image with NaN or
infinite pixels: the direct convolution of the blend, Bladed and Image kernels
([`kernelConvolveDirect()`](../CImgAperture.h#L717-L759)) leaves them out, then adds their
products by the kernel over their footprint, as the FFT path does, so that they only reach the
pixels whose kernel covers them. With Accelerated (the default) and in ZDefocusCImg, such an
image takes the FFT path for these kernels (section 12).

## 9. The output

The slices are merged; the last stage turns the merged result into the output image, inverting
on each pixel what the earlier stages did to the Source ([`writeOutput()`](../CImgAperture.h#L1463-L1496)).
It divides the result by its coverage ([`normalizeByCoverage()`](../CImgAperture.h#L1423-L1439)),
which fills the holes of the far slices (section 8.5); a pixel whose coverage is below $10^{-6}$
([`kMinWeight`](../CImgAperture.h#L63-L64)) is 0. It inverts the Gamma Correction
([`inverseGammaCorrect()`](../CImgAperture.h#L1441-L1448)). It unpremultiplies the colours of an
unpremultiplied RGBA Source ([`unpremultiplyPixel()`](../CImgAperture.h#L1450-L1461)); below an
alpha of $10^{-6}$, which cannot be told from the FFT's round-off (it scales with the image
values), the colours are 0 rather than an arbitrary quotient. Last, [`mixPixel()`](../CImgAperture.h#L1407-L1421)
mixes the pixel with the Source: by Mix clamped to $[0, 1]$ (NaN gives 0) times the Mask (inverted with Invert Mask, through the
fringe with Fringe), and the channels that are not processed (R, G, B, A; A for a single-channel
image) are the Source's.

## 10. The setup outputs

The Output parameter can show, instead of the defocused image, the intermediate results that help
set the effect up; they skip the stages above and read the same model.
[`renderSetup()`](CImgZDefocus.cpp#L1287-L1350) renders two of them. Focal Plane Setup shows
the blur of each pixel before the kernel levels, divided by `Size` and at most Maximum Size over
`Size`: in red for the pixels in front of the focus plane, in green (1) for those in focus, and in
blue for those behind it, with an alpha of 0. With Show Image, the Source at half intensity shows
under the colours, at half intensity too, with its alpha. Layer Setup shows the same colours after
the kernel levels: the kernel radius of each level over `Size` (on the last level, the blur
itself, at most Maximum Size), so that the pixels shown with the same value get the same blur.

[`renderFilterShape()`](CImgZDefocus.cpp#L1352-L1447) renders Filter Shape Setup: the
kernel of the aperture, at a blur radius of 127.5 pixels in a 255x255 image, normalized to a peak
of 1 in all channels: for the Bladed filter, its values with the edge at 1, divided by the
larger of 1 and the magnitude of Inner Brightness, so at most 1 in magnitude (a negative Inner
Brightness shows as negative values). For the Disc it is the area coverage of each output pixel;
the box test around it allows half an output pixel beyond the radius along the smaller axis, where
the Disc's coverage still reaches.

## 11. The parameters

The stages above explain what each parameter does in context; this section lists them in the
order of the plug-in's controls, with their defaults, for reference.

| Parameter | Default | Effect |
|---|---|---|
| R, G, B, A | on | the channels processed; the others are the Source's (section 9) |
| Depth Channel | R | the channel of the Depth input that holds the depth (section 5) |
| Math | Far = 0 | how the Depth value gives the blur and the side of the focus (section 5) |
| Output | Result | the defocused image, or a setup view (section 10) |
| Show Image | on | Focal Plane Setup: the Source under the colours |
| Fill Foreground | on | fill the background hidden by the blurred foreground (section 8.5) |
| Focus Plane (C) | 0 | the Depth value in focus (section 5) |
| Use Focus Point, Focal Point | off, center | read the focus from the Depth at a point, at render time (section 3) |
| Depth of Field | 0 | the in-focus dead zone around the focus (section 5) |
| Blur Inside | on | soften the pixels that the defocus does not blur (section 8.6) |
| Size | 5 | the blur radius at infinity, in canonical pixels (sections 1 and 5) |
| Maximum Size | 10 | the largest blur radius, and the render padding (sections 3 and 6) |
| Automatic Layer Spacing | on | the kernel levels from Maximum Size alone (section 6) |
| Depth Layers, Layer Curve | 50, 1 | without the automatic spacing, the number and spacing of the levels (section 6) |
| Filter Type | Disc | Disc (with Filter Shape), Bladed or Image (section 8.3) |
| Filter Channel, Use Input Channels | A, off | the Image filter's kernel channel, or one per channel (section 8.3) |
| Image Filter, Clamp Image Filter | Cubic, off | how the Image filter is resampled (section 8.3) |
| Filter Shape | 1 | Gaussian at 0, Disc at 1, their blend in between (section 8.3) |
| Aspect Ratio | 1 | width over height of the Disc and Bladed filters (section 8.1) |
| Blades, Roundness, Rotation | 5, 0.2, 0 | the polygon of the Bladed filter (section 8.3) |
| Inner Size, Inner Feather, Inner Brightness | 0.8, 1, 0.8 | its inner polygon (section 8.3) |
| Catadioptric, Catadioptric Size | off, 0.3 | its central hole (section 8.3) |
| Gamma Correction | off | blur in linear light (section 7) |
| Bloom, Bloom Threshold, Bloom Gain | off, 0.8, 2 | boost the out-of-focus highlights (section 7) |
| Mask, Invert Mask, Fringe, Mix | Mix 1 | mix the output with the Source (section 9) |

## 12. Edge cases

The stages handle a few situations that the general description passes over; they are gathered
here, since each one involves several stages.

- **No effect.** [`isIdentity()`](CImgZDefocus.cpp#L1669-L1697) passes the Source through when
  the Depth input is not connected, when no channel is processed, when Mix is 0 or less (or NaN), or when nothing
  changes the image: no blur (`Size` 0, or a Maximum Size of at most $r_0$, where every blur is
  level 0) with Blur Inside, Bloom and Gamma Correction off.
- **Level 0.** A level 0 of radius at most 1 canonical pixel is never blurred (section 6), whatever
  the aperture, and Blur Inside then softens all of it; the in-focus pixels never get a defocus
  kernel, only Blur Inside (section 8.6). The Bloom leaves both alone (section 7).
- **Empty slices.** A slice without pixels has an empty bounding box and is skipped (section 6),
  so its cost is nothing; a render where every pixel is in focus only merges slice 0.
- **Non-square pixels and Aspect Ratio.** The blur radii are canonical: on non-square pixels the
  kernels are ellipses in pixels (section 3), and Aspect Ratio shrinks one axis (section 8.1).
  The Disc keeps its edge half a pixel inside the radius along its larger axis, and in
  proportion along the other. The Image filter ignores both (section 8.1).
- **Render scale.** At a reduced render scale all the radii scale, the Gaussian replaces the
  other apertures, and Blur Inside becomes a Gaussian of the same standard deviation; the kernel
  levels are those of the full-resolution radii, so the slices are the same.
- **Alpha and premultiplication.** The blur works on premultiplied colours (section 4), and the
  alpha is blurred like any channel. The slice masks ignore the alpha: a transparent pixel
  occludes the slices behind it like an opaque one, which does not matter in a flattened image
  but does on a CG element with transparent areas that have a depth.
- **NaN and infinite values.** A NaN depth is at infinity for the depth and disparity maths and
  in focus for Direct and -Direct, and an infinite depth is at infinity (section 5); a NaN at the
  Focal Point falls back to Focus Plane (C) (section 3). The Source values are not filtered: a
  NaN or an infinity reaches the pixels whose kernel covers it, as with any direct convolution,
  and no others. The Disc's prefix sums leave the non-finite pixels out, and a box that holds one
  is summed pixel by pixel ([`boxRowConvolve()`](../CImgAperture.h#L509-L610)). The FFT convolutions
  zero them, and also the finite pixels so large that a frequency would overflow the float range,
  and add their products by the kernel over their footprints afterwards
  ([`cimgConvolveFFT()`](../CImgFFTConvolve.h#L245-L404)); the footprint is the kernel pixels that are not
  zero. An image with a non-finite pixel always takes this FFT path for the Bladed, blend and
  Image filters ([`kernelBlur()`](../CImgAperture.h#L761-L785)), whose direct convolution would also give
  $0\cdot\infty$ = NaN at the zero pixels of the kernel, so both paths give the same footprint.
  The premultiplication is the one of the other plug-ins ([`premultipliedAlpha()`](../CImgAperture.h#L1306-L1313),
  [`premultiply()`](../CImgAperture.h#L1315-L1322)): an alpha at or below 0, or NaN, is 0 and gives colours of
  0, an infinite colour included, and an infinite alpha counts as FLT_MAX. An opaque slice hides
  what is behind it, even a NaN or an infinity ([`mergeOver()`](CImgZDefocus.cpp#L735-L755)). A float product
  that overflows, in the premultiplication, is an infinity, and so is the Bloom's boosted colour
  beyond the float range, a double product converted to float. Only the values whose products
  would overflow are left out of the sums: a finite value much larger than the others (by about
  $10^{7}$ for the float FFT, $10^{16}$ for the double prefix sums) still swamps them, over the
  whole slice on the FFT path and over the rest of its row on the Disc's direct path, since the
  sums round to that value's precision. On the Source edge, a non-finite pixel is repeated over
  the padding beyond it, as any edge pixel (section 4). The output holds no infinity and no NaN:
  the output mix gives an infinity as ±FLT_MAX and a NaN (an infinity and its opposite in
  one kernel, or an infinity over a coverage near 0) as 0.
- **Image borders.** Outside of the Source, the edge pixels are repeated with their depth (section
  4): the borders are neither darkened nor brightened, but a highlight on the border is repeated
  beyond it and gives the border more of its light. The output region of definition is the
  Source's, so an element over transparency does not fade out beyond its bounds.
- **Depth outside its image.** A pixel outside the Depth image has the value 0 (section 5): with a
  Depth smaller than the Source, the pixels outside it get the blur of a depth of 0.
- **Tiles.** A tile is processed with the padding of Maximum Size on each side (section 3), and
  every stage reads only within the kernel of a pixel, so a tile equals the full render up to
  the rounding of the FFT.

## 13. Cost

The slice loop dominates the cost, so the cost model counts its blurs. Let $P$ be the number of
pixels of the processed region, $n_c$ the number of channels (1 to 4), $N$ the number of levels on
each side (at most 50 with the automatic spacing) and $r$ a kernel radius in pixels. Each
non-empty slice blurs $n_c + 1$ channels over its grown bounding box ($2n_c + 2$ for the slices in
front of the focus with Fill Foreground, over a box grown twice as much). Per slice that spans the
whole region, a direct blur costs about

- $`(n_c + 1)\,P\,(4r + 2)`$ for the Gaussian, two 1D passes of $2r + 1$ taps;
- $`(n_c + 1)\,P\,2(2r + 1 + n_e)`$ for the Disc, with $n_e$ the edge pixels of the ellipse, about
  $2r$: linear in $r$;
- $`(n_c + 1)\,P\,(2r + 1)^2`$ for the blend, the Bladed and the Image filters, with one convolution
  per channel for Image with Use Input Channels;

and an FFT blur about $`100\,F`$ per channel, with $F$ the padded FFT area, whatever the kernel
size (section 8.4), so the cost of a slice stops growing with its blur once the FFT is cheaper.

The number of slices depends on the depth. On a depth gradient, the slices are strips, each grown
by its kernel radius, so the cost grows with the number of levels that the gradient spans; with a
scattered depth (foliage, noise), every level used spans the frame, up to $2N + 1$ full-frame
slices (101 from Maximum Size 25 on, 41 at Maximum Size 10). A tile adds the padding of Maximum
Size on each side, so small tiles cost $`(t + 2\,\mathrm{pad})^2/t^2`$ times more than their own
$t^2$ pixels. On the FFT path, each pixel that the FFT leaves out (section 12) costs one kernel
area per slice, as a direct convolution would. The memory is the Source ($n_c$ floats per pixel),
the slice coordinates, the result ($n_c + 1$) and one layer ($n_c + 1$, or $2n_c + 2$), plus
the FFT buffers.

The threads work within each blur: the direct Disc sums its rows in parallel (OpenMP), and the FFT
runs with a single OpenMP thread ([`cimgFFT()`](../CImgFFTConvolve.h#L79-L105)), on the threads of
the FFT library where it has them (FFTW, and pocketfft except on Windows), or else on one thread
(pocketfft on Windows, and CImg's pow2 FFT). After a parallel region, idle OpenMP threads spin for a
while by default before they sleep (GCC's runtime), and compete with the work that follows: the
OpenMP loops of CImg's FFT, around each transform, made a render on a depth gradient, whose large
blurs take the FFT path, slower with 8 threads than with 1 on GCC.

## 14. Porting to the GPU

The cost model of section 13 also says where a GPU would help. The render is a short chain of
per-pixel stages around a loop of up to $2N + 1$ blurs, and those blurs are where the time goes.
They are large, regular convolutions of float images, a good fit for a GPU. A port is worth it for
renders at large sizes or with a scattered depth, where the CPU spends seconds per frame, and is
not worth it for the small blurs of a preview, which a CPU already renders in a fraction of a
second. No stage is a poor fit, but two need care: the Disc's prefix sums, because of their
precision, and the list of the pixels that the FFT leaves out, which is a scatter.

**The per-pixel stages.** [`loadPremultiplied()`](../CImgAperture.h#L1324-L1354) with its edge repeat,
[`sliceCoordinates()`](CImgZDefocus.cpp#L757-L778), [`applyGammaCorrection()`](CImgZDefocus.cpp#L815-L830),
[`applyBloom()`](CImgZDefocus.cpp#L832-L863), [`setSliceLayer()`](CImgZDefocus.cpp#L915-L934),
[`fillHiddenBackground()`](CImgZDefocus.cpp#L696-L733), [`mergeOver()`](CImgZDefocus.cpp#L735-L755) and
[`writeOutput()`](../CImgAperture.h#L1463-L1496) each read and write one pixel (the edge repeat reads a clamped
address). Each is one thread per output pixel, one pass over its image, with no shared memory. The
slice bounding boxes of [`sliceBoxes()`](CImgZDefocus.cpp#L780-L793) are a reduction, with integer min and max
atomics or a tree reduction, both deterministic. The images that stay on the GPU are the Source,
the slice coordinates, the result ($n_c + 1$ channels) and one layer: the memory of section 13,
which fits a GPU of a few GB up to 4K.

**The blurs.** The Gaussian ([`gaussianBlur()`](../CImgAperture.h#L222-L233)) is two separable 1D passes:
one thread per output pixel, its row or column of taps staged in shared (threadgroup) memory, and
one intermediate image. The blend, Bladed and Image filters are a 2D gather with the kernel in
constant or shared memory, $(2r + 1)^2$ taps per pixel, and, as on the CPU, the FFT takes over
above some radius, set by a cost model measured on the GPU. The Disc ([`boxRowConvolve()`](../CImgAperture.h#L509-L610))
needs the prefix sums of each row: a parallel scan per row (one workgroup per row, or a
decoupled look-back scan), then a gather of two prefix values per box. The FFT path
([`cimgConvolveFFT()`](../CImgFFTConvolve.h#L245-L404)) is a library FFT of the padded layer, a per-frequency
product with the kernel's FFT, and an inverse FFT: three passes over the padded area $F$, plus the
kernel's FFT once per slice. Its add-back of the left-out pixels is a scatter; on a GPU it is better
as a gather, each output pixel looping over the left-out pixels within the kernel radius, found
through a compacted list (a stream compaction, which is itself a scan), so that the sum order does
not depend on the scheduling. The kernel weights ([`discWeight()`](../CImgAperture.h#L381-L395), the Bladed
polygon, the Image filter's resampling) stay on the CPU: they are small, computed once per level,
and uploaded.

**Precision and determinism.** The CPU code uses double in two places that matter: the Disc's
prefix sums and the per-pixel accumulation of its boxes. Metal has no double, and consumer CUDA
and OpenCL devices run it many times slower than float. In float, a box, the difference of two
prefix sums of a row of $W$ values of magnitude $v$, has a relative error of about
$`\varepsilon\,W`$, with $\varepsilon = 2^{-24}$ (the prefix sum's own error grows to about
$`\varepsilon\,W^2 v/2`$): $2.4\times 10^{-4}$ on a 4K row, close to the $10^{-3}$ tolerance of the
parity tests and visible in the darks next to a highlight. The scan should therefore restart
every tile of 256 pixels or so (a box then subtracts at most two tile-local sums and adds the
tile totals between them), or use a compensated (two-float) sum; with either, a float kernel
stays within $\varepsilon$ times a tile's sum. CImg runs the transforms in double and stores the
spectrum in float, so a float GPU FFT adds about $\varepsilon\log_2 F$ of relative round-off per
transform: more than the CPU, still far below the tolerance. The NaN and infinity handling of
section 12 relies on IEEE arithmetic: `isfinite()` tests, $0\cdot\infty$ avoided by tests, not by
the compiler. It breaks under fast math, so the GPU kernels must be built without
`--use_fast_math` (CUDA), with `fastMathEnabled` off or `MTLMathModeSafe` (Metal), and without
`-cl-fast-relaxed-math` or `-cl-finite-math-only` (OpenCL). GLSL makes few promises about NaN and
infinity, and some drivers optimize the tests away, so an OpenGL port needs a test of its own
for them. Floating-point atomics would make the sums depend on the thread order; the gathers
above avoid them, so a GPU render can be deterministic, though not bit-identical to the CPU one
(different summation orders).

**The four APIs.** CUDA, Metal and OpenCL all have compute kernels, shared memory and scans,
and differ mostly in their FFT: cuFFT on CUDA, the FFT of MPSGraph on Metal (vDSP runs on the
CPU, not the GPU), clFFT or VkFFT on OpenCL, and VkFFT also covers CUDA and Metal, so one FFT
library can serve all three. The kernel languages are close enough (CUDA C++, the Metal Shading
Language, OpenCL C) for one shared source of the per-pixel stages and the blurs with a few
macros, while the host code (buffers, queues, the FFT plans) stays
per API. OpenGL is different. A fragment shader maps the per-pixel stages, the Gaussian's two
passes and the 2D gathers well (one pass each, through framebuffer objects), but a scan takes
$\log_2 W$ passes, a compaction is awkward, and an FFT is a multi-pass Stockham transform written
by hand. Compute shaders would solve this, but they need OpenGL 4.3, and macOS stops at 4.1.
Texture sampling must stay at pixel centers (`texelFetch`, or nearest filtering): the hardware's
bilinear filtering would resample the image and change the result. For this plug-in, a compute
API comes first: Metal and CUDA, with OpenCL from the same kernel source, since the large blurs,
which need the FFT and the scans, are the whole point of the port, and Resolve renders plug-ins
with CUDA or OpenCL but never with OpenGL. An OpenGL path is worth it later only for the small,
direct kernels.

**OFX integration.** OFX 1.5 describes these renders in `ofxGPURender.h`. A plug-in sets
`kOfxImageEffectPropCudaRenderSupported`, `kOfxImageEffectPropMetalRenderSupported` or
`kOfxImageEffectPropOpenCLRenderSupported` to "true" on its descriptor; in a render where the
host enabled one (`kOfxImageEffectPropCudaEnabled`, `kOfxImageEffectPropMetalEnabled`,
`kOfxImageEffectPropOpenCLEnabled`), the image data are device buffers (OpenCL can also pass
images, with `kOfxImageEffectPropOpenCLSupported`, and upstream `main` adds Metal textures after
1.5.1, with `kOfxImageEffectPropMetalTextureSupported`), and the work goes onto
the host's queue: `kOfxImageEffectPropCudaStream` (if both declare
`kOfxImageEffectPropCudaStreamSupported`), `kOfxImageEffectPropMetalCommandQueue` or
`kOfxImageEffectPropOpenCLCommandQueue`. OpenGL goes through `kOfxImageEffectPropOpenGLRenderSupported`,
`kOfxImageEffectPropOpenGLEnabled` and textures. ZDefocusCImg has no OpenGL render today, so a GPU
render would be new code next to the CPU one, which stays: a host that enables none of these
renders, an OFX 1.4 host among them, which does not know the properties, gets the CPU render,
and `kOfxImageEffectPropCPURenderSupported` (OFX 1.5.1) keeps its default "true". Natron's RB-2.6
host code sets these properties for CUDA, Metal and OpenCL in the builds that have them, to
"true" only when it finds a usable device, and supports OpenGL rendering.

**Effort.** Large: several weeks for one API, mostly in the blurs, the FFT plans and the tests
against the CPU render, then a smaller step for each other API. The order follows the cost: the
per-pixel stages and the Gaussian first (small, and enough to keep the whole slice loop on the
GPU), then the 2D gather of the blend, Bladed and Image filters, the FFT path with its add-back,
and last the Disc's tiled prefix sums, whose precision needs the most testing.

## 15. Known differences from the reference host

ZDefocusCImg has the parameters of the same-named node of the reference host, in the same order,
with the same defaults and ranges, and renders as it does at its defaults, within the differences
below. It follows that node's
features, not its defects. Two of the differences below, the disc's edge and the Blur Inside
kernel, are choices of ours rather than defects of the reference: a build with
`ZDEFOCUS_NK_COMPAT` defined reproduces the reference's instead ([ZDefocus-compat.md](ZDefocus-compat.md)).
The parity tests ([tests/nuke/cases/ZDefocusCImg.py](../../tests/nuke/cases/ZDefocusCImg.py))
record each difference below with a bound on its size.

- **The disc's edge.** The reference's disc edge is softer than the area coverage of ours and
  spreads its weights a little farther out. On an impulse the difference grows as the kernel
  shrinks, from $5.9\cdot10^{-4}$ at a radius of 9.9 to $3.0\cdot10^{-3}$ at about 3.5, and
  reaches $3.5\cdot10^{-3}$ on a ramp, where the image has edges. The Gaussian, with the same
  levels, differs by up to $1.6\cdot10^{-3}$ at a radius of 4, and by at most $3.4\cdot10^{-4}$
  from a radius of 8 on. The kernel levels themselves match the reference's steps within
  $3\cdot10^{-5}$ pixel.
- **The maths.** The reference's -Depth gives the blur $2 - d$ (in units of `Size`) instead of
  $d$ for $C \gt 0$, and its -Depth, Far = 1, Far = -0 and Far = -1 put the pixels that are farther
  than the focus plane in front of it; ZDefocusCImg follows the documented meaning of each math.
- **Blur Inside.** The reference blurs only the pixels whose blur is exactly 0 and leaves the
  other pixels of level 0 sharp, a sharp band between the softened focus and the blurred
  background; ours softens every pixel that the defocus does not blur. Its kernel is also
  slightly stronger: $[0.126653, 0.746694, 0.126653]$ against our $[1/8, 3/4, 1/8]$. At the edge
  of an in-focus region in front of a blurred background, the reference's renders mix the two:
  a dark edge at 0.07 in front of a background at 4.0 blurred by 10 pixels renders 0.57 on its
  edge pixel, with Blur Inside on or off, and with it on, 3.25 on the background pixel next to it.
  Ours keeps both at their values: the defocus leaves the in-focus pixels as they are, and Blur
  Inside blurs them among themselves (section 8.6).
- **The Bloom.** Both multiply a highlight by $`1 + (\mathrm{Gain} - 1)\,R/\mathrm{Maximum\ Size}`$,
  but the reference also boosts the unblurred pixels of level 0, and on non-square pixels counts
  its level 0 as its radius times the pixel aspect ratio; ours leaves the unblurred pixels alone.
  Its threshold applies to the Rec. 601 luma, ours to the Rec. 709 luminance of the plug-in's
  Luminance options.
- **Gamma Correction** gives slightly different values on every pixel: in the parity case, by at most
  $5.2\cdot10^{-3}$ on values up to 2.7.
- **Fill Foreground off** leaves the hidden background unfilled; the reference renders the same
  with its fill on and off.
- **Layer Setup**: the reference's rounds the blur to steps that are not those of its renders;
  ours shows the levels that the blur uses. (Layer Curve itself matches: curves above 1 give the
  levels of 1, and below -1 those of -1, on both.)
- **The Bladed filter's size** follows the blur radius (corners at $r + 1$); the reference's goes
  in steps of one pixel ($\lceil r\rceil + 1/2$), so the two differ by up to half a pixel. At
  Catadioptric Size 1, where the hole covers the whole aperture, both keep the corner tips: at
  the kernel level 10.09, the reference's render puts them around a mean radius of 11.2 pixels
  (its corners at 11.5), ours within half a pixel inside its corners at 11.09, around 10.6. Below a
  Roundness of -0.705 at 3 blades, where ours stops, the reference's shape folds over itself and
  grows again (see Roundness beyond the star-shaped limit, below).
- **The Image filter** is centered and its size follows the blur radius; the reference's kernel
  is half a pixel off to the bottom left, and its size goes in steps and depends on the size of
  the Filter. The reference's legacy resize mode and Filter Bounds, which only act in that mode,
  are not offered.
- **The Focal Point** is read from the Depth at render time; the reference sets the focus when the
  point is moved in its viewer.
- **Inner Size and Inner Feather at 1, Inner Brightness 0**: ours is the uniform polygon, as at
  any other Inner Brightness there; the reference renders NaN on the whole image (also at Inner
  Feather 0.99).

The other differences are values beyond the reference's sliders, where its renders are defects;
ZDefocusCImg renders instead what the parameter means:

- **Filter Shape above 1**: ours is the Disc of 1. The reference's weight is 1 out to Filter
  Shape times the radius and falls off within about 3 pixels beyond it, inside its square kernel
  window of the radius plus one pixel on each side: from about 1.5 on, it renders the whole
  window, a flat square, whatever the value.
- **Inner Size below 0**: ours is 0. The reference keeps the Inner Brightness out to the fraction
  $\lvert s\rvert$ of the edge, then steps up to the feather's line from the signed Inner Size $s$.
- **Inner Size above 1**: inside the edge, both follow the same ramp, and ours puts no light
  outside the edge. The reference also renders light outside the edge, as far as its kernel
  window shows (at Inner Size 1.5, 2 and 3): negative there at 1.5 and 2, and at 3
  negative inside the edge and positive outside.
- **Roundness beyond the star-shaped limit**: ours stops where the sides leave the corners along
  the radius (-3.11 at 5 blades); the reference's sides fold over each other, its centre already
  empty at -3 at 5 blades. The parity tests compare the two at -4.
- **Catadioptric Size above 1**: ours is 1; the reference renders mostly inf or NaN. **Below 0**:
  ours is 0 (no hole); the reference uses its magnitude (it renders -1 as 1).

## 16. Limitations of slice-based depth of field

The differences above are choices; the limitations below are shared by every layered depth of
field, since Scofield's 2.5D method [[7]](#ref-7) (1992) and the analysis of Barsky et al.
[[13]](#ref-13) (2003), [[15]](#ref-15) (2005). Two of the known artifacts are handled by the
stages above: the partial occlusion of a blurred foreground (section 8.5) and the image borders
(section 4). The others remain, and this section says how much each one shows.

### 16.1 Discretization (banding between slices)

All the pixels of a slice get the same blur, so a continuous depth gradient (a floor, a wall seen at
an angle) gets steps of the kernel radius. The eye is most sensitive to these steps near focus,
where the relative blur change is largest.

*Affected* (and so are the reference host's renders): the kernel levels (section 6) are evenly
spaced in $\sqrt{r - r_0}$, so the steps are $2\sqrt{M(r - r_0)}/(N + \tfrac12)$ pixels of radius,
finer near focus: with the defaults (Maximum Size 10, 20 levels), 0.23 pixel at a radius of 1 and
0.88 pixel at 9; with Maximum Size 50 (50 levels), 0.21 pixel at 1 and 1.75 pixels at 40. The final
normalization removes the dark seams ("cracks") that unnormalized layered methods show
[[15]](#ref-15) (2005).

### 16.2 Intensity leakage and halos at depth edges

Gather methods that blur the color image with a per-pixel kernel let a sharp foreground leak into
the blurred background (a halo of foreground color), or a blurred background bleed over the sharp
foreground [[17]](#ref-17) (2004), [[23]](#ref-23) (2007), [[21]](#ref-21) (2007).

*Not affected* in the usual cases. A sharp foreground is in another slice than the blurred
background, so its color never enters the background blur, and the normalization by coverage fills
the background's hole with background colors only (no dark halo). A background is always composited
under nearer slices, so it cannot bleed over them. The remaining issue is the one of section 8.5
(the hidden background is estimated by the visible background around it, which is what most methods
do).

### 16.3 Depth-map aliasing and depth/color misalignment

Each pixel has a single depth. At a depth edge an antialiased depth map gives the edge pixels an
intermediate depth, so they go to an intermediate slice and form a thin outline with an intermediate
blur. Even with a non-antialiased depth map, the antialiased color edge pixels mix foreground and
background colors but belong to only one slice, so a fringe of foreground color gets the background
blur, or the opposite. Estimated depth maps (stereo, monocular) are usually misaligned with the
color edges by a few pixels, and often blurry.

*Affected*, as all single-layer methods. A depth map that is not antialiased limits it: each edge
pixel then has the depth of one side, not a depth in between. Mobile portrait-mode pipelines refine
the depth with edge-aware filtering and matting before rendering [[51]](#ref-51) (2015),
[[54]](#ref-54) (2018).

### 16.4 Highlights and bokeh

Bright bokeh discs only appear if the input is scene-linear and not clipped (the plug-in works in
float, so HDR input works). For display-referred input, Gamma Correction and Bloom (section 7)
brighten the highlights before the blur. With the Gaussian filter there are no bokeh shapes at all.
The kernel is also the same over the whole slice, so there is no cat's-eye bokeh or vignetting, and
no lens aberration [[33]](#ref-33) (2013); and the focus is a single Depth sample, unstable on a
depth edge or a noisy depth map, which a proxy render reads at its own scale.

## 17. References

1. <a id="ref-1"></a>M. Potmesil, I. Chakravarty. A lens and aperture camera model for synthetic image generation. SIGGRAPH '81, Computer Graphics 15(3):297-305, 1981. https://doi.org/10.1145/965161.806818
2. <a id="ref-2"></a>M. Potmesil, I. Chakravarty. Synthetic image generation with a lens and aperture camera model. ACM Transactions on Graphics 1(2):85-108, 1982. https://doi.org/10.1145/357299.357300
3. <a id="ref-3"></a>R. L. Cook, T. Porter, L. Carpenter. Distributed ray tracing. SIGGRAPH '84, Computer Graphics 18(3):137-145, 1984. https://doi.org/10.1145/964965.808590
4. <a id="ref-4"></a>P. Haeberli, K. Akeley. The accumulation buffer: hardware support for high-quality rendering. SIGGRAPH '90, Computer Graphics 24(4):309-318, 1990. https://doi.org/10.1145/97880.97913
5. <a id="ref-5"></a>T. Porter, T. Duff. Compositing digital images. SIGGRAPH '84, Computer Graphics 18(3):253-259, 1984. https://doi.org/10.1145/964965.808606
6. <a id="ref-6"></a>H. Knutsson, C.-F. Westin. Normalized and differential convolution. Proc. IEEE CVPR 1993, pp. 515-523. https://doi.org/10.1109/CVPR.1993.341081
7. <a id="ref-7"></a>C. Scofield. 2 1/2-D depth-of-field simulation for computer animation. In Graphics Gems III (D. Kirk, ed.), Academic Press, 1992, pp. 36-38. https://doi.org/10.1016/B978-0-08-050755-2.50018-X
8. <a id="ref-8"></a>P. Rokita. Fast generation of depth of field effects in computer graphics. Computers & Graphics 17(5):593-595, 1993. https://doi.org/10.1016/0097-8493(93)90010-7
9. <a id="ref-9"></a>P. Rokita. Generating depth-of-field effects in virtual reality applications. IEEE Computer Graphics and Applications 16(2):18-21, 1996. https://doi.org/10.1109/38.486676
10. <a id="ref-10"></a>M. Shinya. Post-filtering for depth of field simulation with ray distribution buffer. Proc. Graphics Interface '94, pp. 59-66, 1994. https://doi.org/10.20380/GI1994.08
11. <a id="ref-11"></a>B. A. Barsky, D. R. Horn, S. A. Klein, J. A. Pang, M. Yu. Camera models and optical systems used in computer graphics: Part I, object-based techniques. ICCSA 2003, LNCS 2669, pp. 246-255. https://doi.org/10.1007/3-540-44842-X_26
12. <a id="ref-12"></a>B. A. Barsky, D. R. Horn, S. A. Klein, J. A. Pang, M. Yu. Camera models and optical systems used in computer graphics: Part II, image-based techniques. ICCSA 2003, LNCS 2669, pp. 256-265. https://doi.org/10.1007/3-540-44842-X_27
13. <a id="ref-13"></a>B. A. Barsky, M. J. Tobias, D. R. Horn, D. P. Chu. Investigating occlusion and discretization problems in image-based blurring techniques. Vision, Video, and Graphics (VVG) 2003, Eurographics. https://doi.org/10.2312/vvg.20031013
14. <a id="ref-14"></a>B. A. Barsky. Vision-realistic rendering: simulation of the scanned foveal image from wavefront data of human subjects. Proc. APGV 2004, pp. 73-81. https://doi.org/10.1145/1012551.1012564
15. <a id="ref-15"></a>B. A. Barsky, M. J. Tobias, D. P. Chu, D. R. Horn. Elimination of artifacts due to occlusion and discretization problems in image space blurring techniques. Graphical Models 67(6):584-599, 2005. https://doi.org/10.1016/j.gmod.2005.01.009
16. <a id="ref-16"></a>B. A. Barsky, T. J. Kosloff. Algorithms for rendering depth of field effects in computer graphics. Proc. 12th WSEAS International Conference on Computers (ICCOMP'08), 2008, pp. 999-1010. (no DOI)
17. <a id="ref-17"></a>J. Demers. Depth of field: a survey of techniques. In GPU Gems (R. Fernando, ed.), chapter 23, Addison-Wesley, 2004. https://developer.nvidia.com/gpugems/gpugems/part-iv-image-processing/chapter-23-depth-field-survey-techniques
18. <a id="ref-18"></a>M. Bertalmío, P. Fort, D. Sánchez-Crespo. Real-time, accurate depth of field using anisotropic diffusion and programmable graphics cards. Proc. 3DPVT 2004, pp. 767-773. https://doi.org/10.1109/TDPVT.2004.1335393
19. <a id="ref-19"></a>M. Kass, A. Lefohn, J. Owens. Interactive depth of field using simulated diffusion on a GPU. Pixar Technical Memo #06-01, 2006. https://web.archive.org/web/2016/http://graphics.pixar.com/library/DepthOfField/
20. <a id="ref-20"></a>T. J. Kosloff, B. A. Barsky. An algorithm for rendering generalized depth of field effects based on simulated heat diffusion. ICCSA 2007, LNCS 4705, pp. 1124-1140. https://doi.org/10.1007/978-3-540-74484-9_99
21. <a id="ref-21"></a>M. Kraus, M. Strengert. Depth-of-field rendering by pyramidal image processing. Computer Graphics Forum 26(3):645-654, 2007 (Eurographics 2007). https://doi.org/10.1111/j.1467-8659.2007.01088.x
22. <a id="ref-22"></a>T. Zhou, J. X. Chen, M. Pullen. Accurate depth of field simulation in real time. Computer Graphics Forum 26(1):15-23, 2007. https://doi.org/10.1111/j.1467-8659.2007.00935.x
23. <a id="ref-23"></a>E. Hammon Jr. Practical post-process depth of field. In GPU Gems 3 (H. Nguyen, ed.), chapter 28, Addison-Wesley, 2007. https://developer.nvidia.com/gpugems/gpugems3/part-iv-image-effects/chapter-28-practical-post-process-depth-field
24. <a id="ref-24"></a>S. Lee, G. J. Kim, S. Choi. Real-time depth-of-field rendering using point splatting on per-pixel layers. Computer Graphics Forum 27(7):1955-1962, 2008 (Pacific Graphics). https://doi.org/10.1111/j.1467-8659.2008.01344.x
25. <a id="ref-25"></a>S. Lee, G. J. Kim, S. Choi. Real-time depth-of-field rendering using anisotropically filtered mipmap interpolation. IEEE Transactions on Visualization and Computer Graphics 15(3):453-464, 2009. https://doi.org/10.1109/TVCG.2008.106
26. <a id="ref-26"></a>S. Lee, E. Eisemann, H.-P. Seidel. Depth-of-field rendering with multiview synthesis. ACM Transactions on Graphics 28(5), article 134, 2009 (SIGGRAPH Asia). https://doi.org/10.1145/1618452.1618480
27. <a id="ref-27"></a>T. J. Kosloff, M. W. Tao, B. A. Barsky. Depth of field postprocessing for layered scenes using constant-time rectangle spreading. Proc. Graphics Interface 2009, pp. 39-46. https://dl.acm.org/doi/10.5555/1555880.1555897
28. <a id="ref-28"></a>S. Lee, E. Eisemann, H.-P. Seidel. Real-time lens blur effects and focus control. ACM Transactions on Graphics 29(4), article 65, 2010 (SIGGRAPH). https://doi.org/10.1145/1778765.1778802
29. <a id="ref-29"></a>X. Yu, R. Wang, J. Yu. Real-time depth of field rendering via dynamic light field generation and filtering. Computer Graphics Forum 29(7):2099-2107, 2010 (Pacific Graphics). https://doi.org/10.1111/j.1467-8659.2010.01797.x
30. <a id="ref-30"></a>L. McIntosh, B. E. Riecke, S. DiPaola. Efficiently simulating the bokeh of polygonal apertures in a post-process depth of field shader. Computer Graphics Forum 31(6):1810-1822, 2012. https://doi.org/10.1111/j.1467-8659.2012.02097.x
31. <a id="ref-31"></a>D. Schedl, M. Wimmer. A layered depth-of-field method for solving partial occlusion. Journal of WSCG 20(3):239-246, 2012. https://www.cg.tuwien.ac.at/research/publications/2012/schedl-2012-dof/
32. <a id="ref-32"></a>D. Schedl, M. Wimmer. Simulating partial occlusion in post-processing depth-of-field methods. In GPU Pro 4, CRC Press, 2013, pp. 187-200. https://doi.org/10.1201/b14077-16
33. <a id="ref-33"></a>J. Wu, C. Zheng, X. Hu, F. Xu. Rendering realistic spectral bokeh due to lens stops and aberrations. The Visual Computer 29(1):41-52, 2013. https://doi.org/10.1007/s00371-012-0673-4
34. <a id="ref-34"></a>T. Sousa. Graphics gems from CryENGINE 3. SIGGRAPH 2013 course "Advances in Real-Time Rendering in Games". https://advances.realtimerendering.com/s2013/
35. <a id="ref-35"></a>J. Jimenez. Next generation post processing in Call of Duty: Advanced Warfare. SIGGRAPH 2014 course "Advances in Real-Time Rendering in Games". https://advances.realtimerendering.com/s2014/
36. <a id="ref-36"></a>J. Moersch, H. J. Hamilton. Variable-sized, circular bokeh depth of field effects. Proc. Graphics Interface 2014, pp. 103-107. https://doi.org/10.1201/9781003059325-13
37. <a id="ref-37"></a>T. McGraw. Fast bokeh effects using low-rank linear filters. The Visual Computer 31(5):601-611, 2015. https://doi.org/10.1007/s00371-014-0986-6
38. <a id="ref-38"></a>K. Selgrad, C. Reintges, D. Penk, P. Wagner, M. Stamminger. Real-time depth of field using multi-layer filtering. Proc. ACM I3D 2015, pp. 121-127. https://doi.org/10.1145/2699276.2699288
39. <a id="ref-39"></a>K. Garcia. Circular separable convolution depth of field. ACM SIGGRAPH 2017 Talks, article 16. https://doi.org/10.1145/3084363.3085022
40. <a id="ref-40"></a>G. Abadie. A life of a bokeh. SIGGRAPH 2018 course "Advances in Real-Time Rendering in Games". https://advances.realtimerendering.com/s2018/
41. <a id="ref-41"></a>D. Gustafsson. Bokeh depth of field in a single pass. Blog post, 2018 (2018-05-04). https://blog.voxagon.se/2018/05/04/bokeh-depth-of-field-in-single-pass.html
42. <a id="ref-42"></a>T. Leimkühler, H.-P. Seidel, T. Ritschel. Laplacian kernel splatting for efficient depth-of-field and motion blur synthesis or reconstruction. ACM Transactions on Graphics 37(4), article 55, 2018 (SIGGRAPH). https://doi.org/10.1145/3197517.3201379
43. <a id="ref-43"></a>L. Franke, N. Hofmann, M. Stamminger, K. Selgrad. Multi-layer depth of field rendering with tiled splatting. Proc. ACM on Computer Graphics and Interactive Techniques 1(1), 2018 (I3D). https://doi.org/10.1145/3203200
44. <a id="ref-44"></a>S. J. Gortler, R. Grzeszczuk, R. Szeliski, M. F. Cohen. The Lumigraph. SIGGRAPH '96, pp. 43-54, 1996. https://doi.org/10.1145/237170.237200
45. <a id="ref-45"></a>M. Levoy, P. Hanrahan. Light field rendering. SIGGRAPH '96, pp. 31-42, 1996. https://doi.org/10.1145/237170.237199
46. <a id="ref-46"></a>J. Shade, S. Gortler, L.-w. He, R. Szeliski. Layered depth images. SIGGRAPH '98, pp. 231-242, 1998. https://doi.org/10.1145/280814.280882
47. <a id="ref-47"></a>A. Isaksen, L. McMillan, S. J. Gortler. Dynamically reparameterized light fields. SIGGRAPH 2000, pp. 297-306. https://doi.org/10.1145/344779.344929
48. <a id="ref-48"></a>R. Ng, M. Levoy, M. Brédif, G. Duval, M. Horowitz, P. Hanrahan. Light field photography with a hand-held plenoptic camera. Stanford University Computer Science Tech Report CSTR 2005-02, 2005. https://graphics.stanford.edu/papers/lfcamera/
49. <a id="ref-49"></a>S. Bae, F. Durand. Defocus magnification. Computer Graphics Forum 26(3):571-579, 2007 (Eurographics 2007). https://doi.org/10.1111/j.1467-8659.2007.01080.x
50. <a id="ref-50"></a>A. Telea. An image inpainting technique based on the fast marching method. Journal of Graphics Tools 9(1):23-34, 2004. https://doi.org/10.1080/10867651.2004.10487596
51. <a id="ref-51"></a>J. T. Barron, A. Adams, Y. Shih, C. Hernández. Fast bilateral-space stereo for synthetic defocus. Proc. IEEE CVPR 2015, pp. 4466-4474. https://doi.org/10.1109/CVPR.2015.7299076
52. <a id="ref-52"></a>T. Hach, J. Steurer, A. Amruth, A. Pappenheim. Cinematic bokeh rendering for real scenes. Proc. 12th European Conference on Visual Media Production (CVMP 2015). https://doi.org/10.1145/2824840.2824842
53. <a id="ref-53"></a>Y. Yang, H. Lin, Z. Yu, S. Paris, J. Yu. Virtual DSLR: high quality dynamic depth-of-field synthesis on mobile platforms. Electronic Imaging 28(18), 2016, DPMI-031. https://doi.org/10.2352/ISSN.2470-1173.2016.18.DPMI-031
54. <a id="ref-54"></a>N. Wadhwa, R. Garg, D. E. Jacobs, B. E. Feldman, N. Kanazawa, R. Carroll, Y. Movshovitz-Attias, J. T. Barron, Y. Pritch, M. Levoy. Synthetic depth-of-field with a single-camera mobile phone. ACM Transactions on Graphics 37(4), 2018 (SIGGRAPH). https://doi.org/10.1145/3197517.3201329, arXiv:1806.04171
55. <a id="ref-55"></a>T. Zhou, R. Tucker, J. Flynn, G. Fyffe, N. Snavely. Stereo magnification: learning view synthesis using multiplane images. ACM Transactions on Graphics 37(4), 2018 (SIGGRAPH). https://doi.org/10.1145/3197517.3201323
56. <a id="ref-56"></a>B. Mildenhall, P. P. Srinivasan, R. Ortiz-Cayon, N. K. Kalantari, R. Ramamoorthi, R. Ng, A. Kar. Local light field fusion: practical view synthesis with prescriptive sampling guidelines. ACM Transactions on Graphics 38(4), 2019 (SIGGRAPH). https://doi.org/10.1145/3306346.3322980
57. <a id="ref-57"></a>X. Zhang, K. Matzen, V. Nguyen, D. Yao, Y. Zhang, R. Ng. Synthetic defocus and look-ahead autofocus for casual videography. ACM Transactions on Graphics 38(4), 2019 (SIGGRAPH). https://doi.org/10.1145/3306346.3323015, arXiv:1905.06326
58. <a id="ref-58"></a>B. Busam, M. Hog, S. McDonagh, G. Slabaugh. SteReFo: efficient image refocusing with stereo vision. ICCV Workshops 2019, pp. 3295-3304. https://doi.org/10.1109/ICCVW.2019.00411, arXiv:1909.13395
59. <a id="ref-59"></a>M.-L. Shih, S.-Y. Su, J. Kopf, J.-B. Huang. 3D photography using context-aware layered depth inpainting. Proc. IEEE/CVF CVPR 2020, pp. 8025-8035. https://doi.org/10.1109/CVPR42600.2020.00805
60. <a id="ref-60"></a>L. Wang, X. Shen, J. Zhang, O. Wang, Z. Lin, C.-Y. Hsieh, S. Kong, H. Lu. DeepLens: shallow depth of field from a single image. ACM Transactions on Graphics 37(6), 2018 (SIGGRAPH Asia). https://doi.org/10.1145/3272127.3275013, arXiv:1810.08100
61. <a id="ref-61"></a>L. Xiao, A. Kaplanyan, A. Fix, M. Chapman, D. Lanman. DeepFocus: learned image synthesis for computational displays. ACM Transactions on Graphics 37(6), 2018 (SIGGRAPH Asia). https://doi.org/10.1145/3272127.3275032
62. <a id="ref-62"></a>K. Purohit, M. Suin, P. Kandula, A. N. Rajagopalan. Depth-guided dense dynamic filtering network for bokeh effect rendering. ICCV Workshops 2019, pp. 3417-3426. https://doi.org/10.1109/ICCVW.2019.00424
63. <a id="ref-63"></a>A. Ignatov, J. Patel, R. Timofte, et al. AIM 2019 challenge on bokeh effect synthesis: methods and results. ICCV Workshops 2019, pp. 3591-3598. https://doi.org/10.1109/ICCVW.2019.00444
64. <a id="ref-64"></a>A. Ignatov, J. Patel, R. Timofte. Rendering natural camera bokeh effect with deep learning. CVPR Workshops 2020, pp. 1676-1686. https://doi.org/10.1109/CVPRW50498.2020.00217, arXiv:2006.05698
65. <a id="ref-65"></a>A. Ignatov, R. Timofte, et al. AIM 2020 challenge on rendering realistic bokeh. ECCV 2020 Workshops, LNCS, pp. 213-228. https://doi.org/10.1007/978-3-030-67070-2_13. arXiv:2011.04988
66. <a id="ref-66"></a>S. Dutta, S. D. Das, N. A. Shah, A. K. Tiwari. Stacked deep multi-scale hierarchical network for fast bokeh effect rendering from a single image. CVPR Workshops 2021, pp. 2398-2407. https://doi.org/10.1109/CVPRW53098.2021.00272
67. <a id="ref-67"></a>J. Peng, X. Luo, K. Xian, Z. Cao. Interactive portrait bokeh rendering system. Proc. IEEE ICIP 2021, pp. 2923-2927. https://doi.org/10.1109/ICIP42928.2021.9506674
68. <a id="ref-68"></a>J. Peng, Z. Cao, X. Luo, H. Lu, K. Xian, J. Zhang. BokehMe: when neural rendering meets classical rendering. Proc. IEEE/CVF CVPR 2022, pp. 16262-16271. https://doi.org/10.1109/CVPR52688.2022.01580, arXiv:2206.12614
69. <a id="ref-69"></a>J. Peng, J. Zhang, X. Luo, H. Lu, K. Xian, Z. Cao. MPIB: an MPI-based bokeh rendering framework for realistic partial occlusion effects. ECCV 2022, LNCS, pp. 590-607. https://doi.org/10.1007/978-3-031-20068-7_34, arXiv:2207.08403
70. <a id="ref-70"></a>A. Ignatov, R. Timofte, et al. Realistic bokeh effect rendering on mobile GPUs, Mobile AI & AIM 2022 challenge: report. ECCV 2022 Workshops, LNCS, pp. 153-173, 2023. https://doi.org/10.1007/978-3-031-25066-8_7, arXiv:2211.06769
71. <a id="ref-71"></a>X. Luo, J. Peng, K. Xian, Z. Wu, Z. Cao. Defocus to focus: photo-realistic bokeh rendering by fusing defocus and radiance priors. Information Fusion 89:320-335, 2023. https://doi.org/10.1016/j.inffus.2022.08.023
72. <a id="ref-72"></a>T. Seizinger, M. V. Conde, M. Kolmet, T. E. Bishop, R. Timofte. Efficient multi-lens bokeh effect rendering and transformation. CVPR Workshops 2023, pp. 1633-1642. https://doi.org/10.1109/CVPRW59228.2023.00165
73. <a id="ref-73"></a>M. V. Conde, M. Kolmet, T. Seizinger, T. E. Bishop, R. Timofte, et al. Lens-to-lens bokeh effect transformation. NTIRE 2023 challenge report. CVPR Workshops 2023, pp. 1643-1659. https://doi.org/10.1109/CVPRW59228.2023.00166
74. <a id="ref-74"></a>Y. Sheng, Z. Yu, L. Ling, Z. Cao, X. Zhang, X. Lu, K. Xian, H. Lin, B. Benes. Dr.Bokeh: DiffeRentiable occlusion-aware bokeh rendering. Proc. IEEE/CVF CVPR 2024, pp. 4515-4525. https://doi.org/10.1109/CVPR52733.2024.00432, arXiv:2308.08843
75. <a id="ref-75"></a>J. Peng, Z. Cao, X. Luo, K. Xian, W. Tang, J. Zhang, G. Lin. BokehMe++: harmonious fusion of classical and neural rendering for versatile bokeh creation. IEEE TPAMI 47(3):1530-1547, 2025. https://doi.org/10.1109/TPAMI.2024.3501739
76. <a id="ref-76"></a>J. Deng, X. Zhou, H. Tian, Z. Pan, D. Aguiar. GBSD: generative bokeh with stage diffusion. arXiv:2306.08251, 2023 (short version at ICASSP 2024, pp. 7070-7074, https://doi.org/10.1109/ICASSP48485.2024.10447874). https://arxiv.org/abs/2306.08251
77. <a id="ref-77"></a>A. Fortes, T. Wei, S. Zhou, X. Pan. Bokeh Diffusion: defocus blur control in text-to-image diffusion models. SIGGRAPH Asia 2025 Conference Papers, article 160. https://doi.org/10.1145/3757377.3763906. arXiv:2503.08434. https://arxiv.org/abs/2503.08434
78. <a id="ref-78"></a>C. Zhu, Q. Fan, Q. Zhang, J. Chen, H. Zhang, C. Xu, B. Shi. BokehDiff: neural lens blur with one-step diffusion. Proc. IEEE/CVF ICCV 2025, pp. 1369-1379. https://doi.org/10.1109/ICCV51701.2025.00887. arXiv:2507.18060. https://arxiv.org/abs/2507.18060
79. <a id="ref-79"></a>Y. Yang, S. Zheng, Q. Yang, J. Chen, B. Wu, X. He, D. Cai, B. Li, P.-T. Jiang. Any-to-Bokeh: arbitrary-subject video refocusing with video diffusion model. arXiv:2505.21593, 2025. https://arxiv.org/abs/2505.21593
80. <a id="ref-80"></a>T. Seizinger, F.-A. Vasluianu, M. V. Conde, Z. Wu, R. Timofte. Bokehlicious: photorealistic bokeh rendering with controllable apertures. Proc. IEEE/CVF ICCV 2025, pp. 8908-8917. https://doi.org/10.1109/ICCV51701.2025.00833. arXiv:2503.16067. https://arxiv.org/abs/2503.16067
81. <a id="ref-81"></a>L. Shi, S. Zheng, Z. Wang, H. Zhang, J. Chen, B. Li, S. Chen, P.-T. Jiang. Towards photorealistic and efficient bokeh rendering via diffusion framework. CVPR 2026. arXiv:2605.07429. https://arxiv.org/abs/2605.07429
82. <a id="ref-82"></a>X. Hou, X. Li, Z. Yue, C. C. Loy. AnyBokeh: physics-guided any-to-any bokeh editing with optical fingerprint transfer. arXiv:2606.31959, 2026. https://arxiv.org/abs/2606.31959
83. <a id="ref-83"></a>H. Nagasubramaniam, R. Younes. Bokeh effect rendering with vision transformers. TechRxiv preprint, 2022. https://doi.org/10.36227/techrxiv.17714849 (preprint)
84. <a id="ref-84"></a>R. Ranftl, K. Lasinger, D. Hafner, K. Schindler, V. Koltun. Towards robust monocular depth estimation: mixing datasets for zero-shot cross-dataset transfer. IEEE TPAMI 44(3):1623-1637, 2022. https://doi.org/10.1109/TPAMI.2020.3019967, arXiv:1907.01341
85. <a id="ref-85"></a>L. Yang, B. Kang, Z. Huang, X. Xu, J. Feng, H. Zhao. Depth Anything: unleashing the power of large-scale unlabeled data. Proc. IEEE/CVF CVPR 2024, pp. 10371-10381. https://doi.org/10.1109/CVPR52733.2024.00987, arXiv:2401.10891
86. <a id="ref-86"></a>L. Yang, B. Kang, Z. Huang, Z. Zhao, X. Xu, J. Feng, H. Zhao. Depth Anything V2. NeurIPS 2024 (Advances in Neural Information Processing Systems 37), pp. 21875-21911. https://doi.org/10.52202/079017-0688. arXiv:2406.09414. https://arxiv.org/abs/2406.09414
