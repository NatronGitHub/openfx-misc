# DirBlur: how the directional blur works

## TL;DR

DirBlur blurs each output pixel as the plain mean of point samples of the Source, taken one way only from the pixel: along a fixed direction (Linear), towards a centre (Zoom), or along an arc around a centre (Radial). Quality renders that blur on a copy of the Source made Quality times smaller and scales the result back up. DirBlurBare is the same blur without that shrink, and only divides Length and Center. This document describes DirBlur version 2 (`net.sf.openfx.DirBlur` 2.x, in [`DirBlur.cpp`](DirBlur.cpp)). Version 1, which is obsolete and kept only so that old projects still load, is a different directional blur: it averages transformed copies of the image (see [`Transform.cpp`](../Transform/Transform.cpp)).

## Summary

The plug-in renders each pixel of the output independently. It first works out the settings that every pixel shares: the type, the number of samples, the spacing of the samples, and the centre or direction. All of these are in pixels of the image actually being rendered, so they take the render scale, the pixel aspect ratio of the Source and the Quality divisor into account. For each pixel it then lists the positions of its samples. Every position is rounded to the nearest pixel of the Source, and the values read there are added up. The sum is divided by the number of samples. Every sample has the same weight: there is no filtering and no interpolation, only nearest-pixel reads.

The three types differ only in where the samples go. Linear steps from the pixel against a direction given by Angle, or by Center and Target. Zoom steps along the ray from the pixel towards the centre, and does not go past the centre (with a holdout, at most one pixel past it). With a negative Length it steps away from the centre instead. Radial turns the pixel around the centre, so that its samples lie on the circle through the pixel. With a negative Length it turns clockwise. Pixel Aspect stretches the geometry horizontally: the blur is done as if the pixels were that many times wider than high.

Zoom has two extra controls. Pixel Offset makes the first samples of each pixel black, or, when negative, adds samples before the pixel. Holdout leaves out the samples that fall on pixels where a chosen channel of the Source is not zero, and walks on to replace them. The divisor stays the same in both cases, so a negative Pixel Offset can brighten the image.

Quality above 1 trades sharpness for speed. The plug-in averages the Source over boxes of $q \times q$ pixels, where $q$ is Quality (an integer, at least 1). It blurs that small image with Length and Center divided by $q$, and enlarges the result bilinearly. Pixel centres are kept aligned at every step, so the blur does not move when Quality changes. Before any render, the host asks which pixels the plug-in writes and which it reads: the region of definition grows the Source by the reach of the samples, and the regions of interest ask for the pixels those samples can read.

## Introduction

This document follows a render in the order the code runs it. The parameters section comes first, because every later stage reads them. Next come the shared settings, computed once per render: this is where the render scale, the pixel aspect ratio and Quality turn the parameters into pixel units. The geometry sections follow. They describe where the samples of one pixel fall, and they are the heart of the algorithm: Linear, then Zoom, then Zoom's Pixel Offset and Holdout, which change which of its samples count, then Radial. Quality is explained after the geometry, because it reuses the whole blur on a smaller image, and the output stage, which masks and mixes the blur, ends the render. The regions of definition and of interest come next: the host asks for them before it renders, but they follow from the reach of the samples, so they are easier to read once the geometry is known. The last sections cover the edge cases, the cost, how the blur would run on a GPU, and the known differences from the reference host's node, so that a reader can tell intended behaviour from accident.

The pipeline of one render, from the parameters to the output pixels, is:

```mermaid
flowchart TD
    P[Parameters] --> S["blurSettings(): samples, spacing, centre or direction"]
    S --> Q{Quality q > 1<br/>and not the bare op?}
    Q -- no --> B["multiThreadProcessImages(): for each pixel, smear(),<br/>or for each row, linearRow() (Linear)"]
    Q -- yes --> SH["shrinkSource(): box means of q × q pixels"]
    SH --> BS["the same blur on the small image"]
    BS --> UP["enlargeRow(): bilinear enlargement"]
    B --> O["output(): mask, mix, channels not blurred"]
    UP --> O
```

The settings are computed once. A render without Quality samples each output pixel directly. A render with Quality runs the same per-pixel blur on the shrunk image, then enlarges it. Both paths end in the same masking and mixing step.

## Parameters

The stages below refer to these parameters by name. They are in panel order:

- **Type**: Zoom (the default), Radial or Linear.
- **R, G, B, A**: the channels that are blurred (R, G and B by default). The others keep the Source.
- **Holdout** (Zoom): None, R, G, B or A. The samples on pixels where this channel of the Source is not zero are left out.
- **Center** (Zoom, Radial; Linear with Use Target): the centre of the blur, default (320, 240).
- **Length**: 5 by default; pixels for Linear and Zoom, degrees for Radial. A negative value reverses Zoom (away from the centre) and Radial (clockwise). For Linear, its size is the length and its sign does not change the blur.
- **Angle** (Linear): the direction, in degrees: 0 is up, 90 is right; 45 by default.
- **Target** and **Use Target** (Linear): the direction goes from Center to Target instead of Angle; Target defaults to (480, 240).
- **Samples**: samples per pixel of Length (per degree for Radial), at least 1; 1 by default.
- **Pixel Aspect**: the blur is done as if the pixels were this many times wider than high, 1 by default. Negative values mirror the blur horizontally.
- **Quality**: an integer; $q = \max(1, \text{Quality})$ divides the image size, 1 by default (the best).
- **Pixel Offset** (Zoom): an integer number of samples; 0 by default.
- **Mix**, **Mask**, **Invert Mask**, **Fringe**: the usual masking and mixing of the result with the Source. Fringe applies the blur only at the soft edge of the mask.

Throughout, $x, y$ are pixel indices of the image being rendered. Pixel $x$ covers $[x, x+1)$ and is sampled at its index, $x$, which stands for its centre $x + 0.5$. $L$ is the length in those pixels, $s$ is Samples, $a$ is Pixel Aspect, $q$ is the Quality divisor, and $p$ is the pixel aspect ratio of the Source clip, which converts canonical coordinates to pixels (it is not the Pixel Aspect parameter $a$).

## The shared settings

The parameters are in canonical coordinates, but the blur works on pixels of the rendered image. So the first stage, [`blurSettings`](DirBlur.cpp#L1396-L1420), converts everything once per render, before any pixel is touched. It calls one function per part, so that each conversion can be read on its own.

[`sampleSettings`](DirBlur.cpp#L1425-L1441) computes the length in pixels, $L = |\text{Length}| \cdot r / q$, where $r$ is the horizontal render scale. Lengths are horizontal pixels of the full image, which is why only the horizontal render scale is used. It also fixes the number of samples ([`sampleCount`](DirBlur.cpp#L214-L221)). Linear takes $n = \lceil L s \rceil$ samples, the samples closer than the length. Zoom takes $n = \lfloor L s \rfloor$ samples, the whole steps in the length. Both counts are clamped to $[1, 32768]$, and the first sample is always the pixel itself. Above 32768 samples, the samples are spread evenly over the whole length instead of being $1/s$ apart. This bounds the render time.

The geometry then depends on the type. [`linearGeometry`](DirBlur.cpp#L1447-L1460) turns the direction into a step per sample. [`centreGeometry`](DirBlur.cpp#L1465-L1479) places the centre of Zoom and Radial in the pixels of the (possibly shrunk) image. Let $(c_x, c_y)$ be the centre in pixels, measured from the bottom-left corner of pixel $(0, 0)$:

```math
c_x = \frac{\text{Center}_x \cdot r}{p}, \qquad c_y = \text{Center}_y \cdot r .
```

The centre used by the samples is the index of the pixel whose centre it is, in the image $q$ times smaller:

```math
z_x = \frac{c_x}{q} - \frac{1}{2}, \qquad z_y = \frac{c_y}{q} - \frac{1}{2} .
```

The division by $q$ is done on the position measured from the corner, not on the index. That is what keeps the blur in place at every Quality, and the Quality section comes back to it. Finally, [`zoomOptions`](DirBlur.cpp#L1484-L1493) reads the direction of Zoom (outward for a negative Length), Pixel Offset ([`pixelOffsetSamples`](DirBlur.cpp#L1170-L1181)) and Holdout. A Length of 0 is no blur at all, whatever Pixel Offset and Holdout are. At Quality 1, and in DirBlurBare, that makes the plug-in an identity ([`isIdentity`](DirBlur.cpp#L1548-L1586)); at a Quality above 1, DirBlur still shrinks and enlarges the Source.

All later stages work in these pixel units. The geometry sections that follow take $z_x, z_y$, $L$, $n$ and $s$ as given.

## Linear: samples along a direction

Linear is the simplest geometry, so it comes first. Its direction is a unit vector $(d_x, d_y)$, worked out by [`linearDirection`](DirBlur.cpp#L1116-L1144). With Angle $\alpha$, it is $(\sin\alpha, \cos\alpha)$, so 0 is up and 90 is right. With Use Target, it is the vector from Center to Target, with $x$ divided by the pixel aspect ratio of the Source, then normalised. When Target is on Center there is no direction: each pixel is its only sample, so the plug-in is an identity at Quality 1 and in DirBlurBare (at a higher Quality, DirBlur still shrinks and enlarges the Source).

Sample $k$ of the pixel $(x, y)$ is at

```math
\left(x - \frac{k}{s}\,\frac{d_x}{a},\; y - \frac{k}{s}\, d_y\right), \qquad k = 0, \dots, n - 1,
```

so the samples go back against the direction. A Pixel Aspect $a$ divides the horizontal step, as if the pixels were $a$ times wider. Each position is rounded to the nearest pixel with [`nearestPixel`](DirBlur.cpp#L199-L206), $\lfloor v + 0.5 \rfloor$, so halves go up. Then it is moved to the nearest pixel of the format, which makes Linear read the edge pixels outside the format. Outside the Source but inside the format, it reads black.

Linear is summed row by row in [`linearRow`](DirBlur.cpp#L868-L904). Every pixel of a row has the same offsets, so the loop adds sample $k$ of every pixel, then sample $k + 1$. The figure below shows the samples of one pixel (red) with Length 8, Angle 60 and Samples 1. The shaded pixels are the ones the samples read.

<img src="doc/linear.png" width="432" alt="Linear samples">

The eight samples step down and to the left, against the direction up-right, one pixel of length apart. Each one lands on the pixel nearest to it.

## Zoom: samples towards the centre

Zoom replaces the fixed direction of Linear with one direction per pixel: the ray from the pixel to the centre. [`zoomRay`](DirBlur.cpp#L706-L739) computes that ray. The vector from the centre is $(v_x, v_y) = (x - z_x, y - z_y)$, and with Pixel Aspect its length is

```math
\ell = \sqrt{(a\,v_x)^2 + v_y^2} .
```

Sample $k$ of the pixel is at

```math
\left(x - \frac{k}{s}\,\frac{a\,v_x}{\ell\,|a|},\; y - \frac{k}{s}\,\frac{v_y}{\ell}\right),
```

$1/s$ pixel apart along the ray, towards the centre, or away from it with a negative Length (the signs of both steps change). A pixel closer to the centre than $L$ would overshoot it, so it takes only $\max(1, \lfloor \ell s \rfloor)$ samples, and the samples of the plain walk do not go past the centre (with a holdout, the walk may go one pixel past it, as the next section explains). The pixel at the centre ($\ell = 0$) has no direction, so it is its only sample ([`zoom`](DirBlur.cpp#L781-L799)).

<img src="doc/zoom.png" width="432" alt="Zoom samples">

In the figure, Length is 6 and Samples is 2, so there are twelve samples half a pixel apart, on the line from the red pixel to the green cross. The shaded pixels show that a sample reads the nearest pixel, so two samples often read the same pixel.

The walk along the ray, [`zoomWalk`](DirBlur.cpp#L741-L779), also applies Pixel Offset and Holdout. Those two controls are described next, because they change which samples count.

## Pixel Offset and Holdout (Zoom)

The plain walk of the previous section takes samples $k = 0, \dots, n-1$, each $k/s$ pixels along the ray. Pixel Offset and Holdout change that list without changing its divisor, $n$.

A positive Pixel Offset (at the render scale, `skip`) makes the first `skip` samples black: they still count in the divisor, so the pixel darkens. A negative one adds $|\text{skip}|$ samples before the pixel, at $k = -|\text{skip}|, \dots, -1$. These are on the far side from the centre, or towards it with a negative Length, and they are not counted in the divisor, so the pixel can become brighter than the Source. At most 32768 are added; beyond that, the extra samples are cut, not spread. The pixel at the centre, which has no direction, is kept whatever Pixel Offset is.

Holdout names a channel. A sample that lands on a pixel where that channel of the Source is not zero is left out, and the walk goes on to replace it. The walk ends when it has $n$ samples, or when it is more than one pixel past the centre along the ray. Away from the centre, it ends when it is more than $L$ from the pixel. A guard of $2^{24}$ steps bounds the walk. With a holdout and a negative Pixel Offset, the added samples count towards the $n$ wanted and are never left out.

```mermaid
flowchart LR
    K["k = min(0, skip)"] --> B{"0 ≤ k < skip?"}
    B -- yes --> BLK["black sample, taken += 1"] --> N
    B -- no --> T["t = k / s"] --> F{"holdout and t > tMax?"}
    F -- yes --> E[stop]
    F -- no --> H{"held pixel?"}
    H -- yes --> N["k += 1"]
    H -- no --> A["add the sample;<br/>taken += 1 if k ≥ 0 or with a holdout"] --> N
    N --> C{"(k < 0 or taken < wanted)<br/>and k < 2^24?"}
    C -- yes --> B
    C -- no --> E
```

The loop above is [`zoomWalk`](DirBlur.cpp#L741-L779): `skip` is the Pixel Offset, `wanted` is $n$ (plus the added samples, with a holdout), and `tMax` is the distance limit along the ray. Without a holdout, the samples that a negative Pixel Offset adds ($`k \lt 0`$) are not counted in `taken`, so the walk still takes its $n$ samples from $k = 0$; with a holdout, they count towards `wanted`, which includes them.

## Radial: samples on an arc

Radial keeps Zoom's centre but moves the samples around it instead of towards it. [`radial`](DirBlur.cpp#L819-L844) works in polar coordinates, with $x$ multiplied by Pixel Aspect. The pixel is at distance $`\rho = \sqrt{(a\,v_x)^2 + v_y^2}`$ from the centre. Its start angle is $`\varphi_0 = \arctan\left(\frac{v_y}{a\,v_x}\right)`$, given by [`radialStartAngle`](DirBlur.cpp#L803-L817): it is $\pm\pi/2$ on the vertical line through the centre. Left of the centre the distance is taken negative instead of adding half a turn: let $\rho_\pm$ be that signed distance, and $\delta$ the angle between two samples, negative for a clockwise blur. Sample $k$ is at

```math
\left(z_x + \frac{\rho_\pm \cos(\varphi_0 + k\,\delta)}{a},\; z_y + \rho_\pm \sin(\varphi_0 + k\,\delta)\right),
```

on the ellipse through the pixel, $1/|a|$ times as wide as it is high (a circle at Pixel Aspect 1).

Length is an angle $\theta$ here, in degrees, so it does not depend on the render scale. [`radialSamples`](DirBlur.cpp#L243-L262) picks $\delta$. Near the centre the samples are $1/s$ degree apart, and there are $\lfloor \theta s \rfloor + 1$ of them. Far from the centre, one pixel of arc, $\arcsin(1/\rho)$, is less than a degree, so the samples are one pixel of arc apart divided by $s$, and there are as many as fit in $\theta$, rounded up. This keeps the samples about one pixel apart everywhere. The same cap of 32768 samples spreads them over the arc when there would be more.

<img src="doc/radial.png" width="432" alt="Radial samples">

The red pixel is turned 40 degrees counter-clockwise around the green cross, one degree per sample, at Pixel Aspect 1. The samples follow the circle through the pixel, and the shaded pixels are the ones they read.

## Quality: the blur of a smaller image

The geometry sections assumed $q = 1$. Quality $`q \gt 1`$ reuses all of them on an image $q$ times smaller, so it can be explained only now. The steps are in [`processShrunk`](DirBlur.cpp#L662-L693).

```mermaid
flowchart LR
    S["Source"] --> M["shrinkSource(), boxMeans():<br/>pixel i = mean of the box q i … q i + q - 1"]
    M --> B["the same blur, Length / q,<br/>centre at index c / q - 1/2"]
    B --> U["enlargeRow(), upTap():<br/>output x reads (x + 1/2) / q - 1/2, bilinear"]
    U --> O["output()"]
```

First, [`shrinkSource`](DirBlur.cpp#L599-L620) and [`boxMeans`](DirBlur.cpp#L622-L660) make each pixel $i$ of the small image the mean of the box of pixels $q i$ to $q i + q - 1$ of the Source. The pixels beyond the Source count as its edge pixels ([`boxAxis`](DirBlur.cpp#L496-L519)). The small image runs from box $\lfloor (a_1 + h)/q \rfloor - 1$ to box $\lfloor (a_2 + h)/q \rfloor$, where the Source covers the pixels $a_1$ to $a_2 - 1$ on that axis and $h = \lfloor (q - 1)/2 \rfloor$ ([`shrinkRange`](DirBlur.cpp#L286-L296)): the boxes that cover the Source and one box beyond each edge, unless the box at that edge already lies mostly outside of the Source. The boxes beyond the Source take its edge pixels, so that the bilinear enlargement near the edge reads an image clamped at its edge. Second, the blur of the earlier sections runs on that small image with the same settings. Length is already divided by $q$, and the centre sits at index $c/q - 1/2$. Third, [`enlargeRow`](DirBlur.cpp#L999-L1027) enlarges the result: output pixel $x$ reads the small image at $(x + 0.5)/q - 0.5$ ([`upTap`](DirBlur.cpp#L979-L998)), bilinearly, with the edges repeated. The window of the small image that a render window reads comes from [`enlargeReads`](DirBlur.cpp#L302-L310) and [`shrinkWindows`](DirBlur.cpp#L1829-L1891).

All three steps keep pixel centres aligned. Small pixel $i$ has its centre at $q i + q/2$ at full size. The centre index $c/q - 1/2$ is at full-size position $c$. The enlargement maps each output centre to the same point of the small image. So a lower Quality blurs more coarsely but in the same place.

<img src="doc/quality.png" width="432" alt="Quality 3">

The figure shows Zoom at Quality 3. The orange boxes are the pixels of the small image, and the red one is the pixel being blurred. Length 9 is 3 pixels of the small image, so with Samples 2 the pixel takes 6 samples, half a small pixel apart, drawn at their full-size positions. They land on 3 boxes, the shaded ones, since each sample reads the nearest pixel of the small image. The cross is the centre, which stays where it is at full size.

DirBlurBare skips the shrink and the enlargement. It only divides Length (Linear, Zoom) and the centre (Zoom, Radial) by $q$, at full resolution, so its centre moves towards the origin. It is the inner step of DirBlur, kept as a separate, obsolete plug-in: DirBlur is DirBlurBare plus the shrink and the enlargement. In the code the two share everything; the `_bare` flag of the plug-in only turns the shrink off.

```mermaid
flowchart TB
    subgraph DirBlur
        A1[Source] --> A2["shrink q × q"] --> A3["blur: Length / q, centre / q"] --> A4["enlarge q ×"] --> A5[output]
    end
    subgraph DirBlurBare
        B1[Source] --> B3["blur: Length / q, centre / q, full size"] --> B5[output]
    end
```

## Output

The last stage of a render, [`output`](DirBlur.cpp#L961-L977), is common to both paths, with and without Quality. The blurred value is masked and mixed with the Source (Mix and the Mask clip). The channels that are not blurred take the Source value under the pixel.

## Regions of definition and of interest

With the pixels defined, two questions remain, which the host asks before it renders: which pixels the plug-in writes, and which ones it reads. [`getRegionOfDefinition`](DirBlur.cpp#L1783-L1827) answers the first. It grows the Source by the reach of the samples, one function per type ([`blurRod`](DirBlur.cpp#L1675-L1699)). For Linear and Zoom, that reach comes from one function, [`sampleReach`](DirBlur.cpp#L1192-L1225), which the regions of interest use too:

- [`linearRod`](DirBlur.cpp#L1705-L1725): by $\lfloor |L d_x| / |a| \rfloor + 1$ horizontally and $\lfloor |L d_y| \rfloor + 1$ vertically, on each side: the samples step by $d_x / a$ along $x$.
- [`zoomRod`](DirBlur.cpp#L1733-L1751): by $\lfloor R \max(1, 1/|a|) \rfloor + 1$ horizontally and $\lfloor R \rfloor + 1$ vertically, where $R$ is $L$ or the reach of the samples a negative Pixel Offset adds, whichever is larger. The region always covers the centre with one pixel around it. With a negative Length the same bound holds: the samples go away from the centre, so a pixel outside of the box of the Source and the centre reads the Source only within that reach.
- [`radialRod`](DirBlur.cpp#L1757-L1778): to the box of the ellipse around the centre through the farthest corner of the Source, plus one pixel. A pixel reads the Source only if its distance $\rho$ (with $x$ times $a$) is at most that of the farthest corner, $\rho_{\max}$, so the box spans $\rho_{\max} / |a|$ on each side horizontally and $\rho_{\max}$ vertically.

Linear's region is the Source grown by the reach of the samples; past the format, where Linear repeats the format's edge pixels, the region cuts that extension at the reach. Zoom grows the box of the Source and the centre by its reach; Radial is the box of the ellipse. Within the format, each region holds every pixel the samples can fill. At Quality above 1, the region is that of the small image's blur, enlarged and cut at the centres of its outer boxes.

[`getRegionsOfInterest`](DirBlur.cpp#L1591-L1669) answers the second question. Linear and Zoom without a holdout read up to the reach of their samples around the render window; Linear also reads the nearest pixels of the format. Radial, and Zoom with a holdout, can read anywhere in the Source. With Quality, the plug-in reads the boxes behind the small pixels it uses.

## Edge cases

The geometry above has a few points where the formulas need care. Each case below says what the plug-in does and why:

- **Centre on a pixel.** The pixel at the centre has no direction, so for Zoom it is its only sample, and for Radial all of its samples are the centre. The pixels on the centre's row and column are treated like any other: their start angle is $0$ or $\pm\pi/2$ from [`radialStartAngle`](DirBlur.cpp#L803-L817), with no special turn.
- **Ties.** A sample exactly half-way between two pixels reads the upper one ($\lfloor v + 0.5 \rfloor$). This rule stays the same when the image moves by whole pixels, which round-to-even would not.
- **Negative Length.** Zoom walks away from the centre for up to $L$, and Radial turns clockwise. Linear ignores the sign.
- **Pixel Aspect.** It is clamped to $[10^{-6}, 10^{6}]$ in size ([`pixelAspect`](DirBlur.cpp#L1145-L1155)), keeping its sign. 0 and NaN give $10^{-6}$, the limit of a very narrow pixel, so the samples that move horizontally move very far. A negative value mirrors the blur horizontally.
- **Quality.** It is an integer, as the reference's. Even and odd values both keep the centre in place, and a Length of 0 at Quality above 1 still shrinks and enlarges, so the result is the softened Source rather than an identity.
- **Very many samples.** Above 32768 samples per pixel the samples are spread over the length or arc. This keeps the render time bounded, at the cost of sparser samples.
- **Infinite Source.** The small image of Quality covers only the Source image the host gave, plus one box beyond each edge, so an infinite Source does not make an infinite image.

## Cost

Each output pixel costs one read per sample, so the render time is proportional to the number of output pixels times the number of samples: $n \approx L s$ for Linear and Zoom, and about $`\theta \rho\, s / 57.3`$ for Radial far from the centre. Linear is summed row by row, so its reads are sequential within a row. Zoom with a holdout may walk further than $n$ steps to replace held samples, up to $2^{24}$ steps. Quality $q$ divides the number of blurred pixels by $q^2$, and for Linear and Zoom also Length by $q$, so their blur costs about $q^3$ times less (Radial, whose Length is an angle, about $q^2$). The box means and the bilinear enlargement add a cost proportional to the image size.

## Porting to the GPU

The cost of the previous section is that of a gather: every output pixel reads its own samples and writes only itself, with no state shared between pixels. That is the shape a GPU runs best, so a port is possible, and for large Lengths or many Samples it is worth it: a 1920x1080 frame at the slider ends takes minutes on the CPU, and almost all of that time is in the sample loops, which a GPU runs one output pixel per thread. DirBlur has no GPU render today; the CPU path described above is the only one.

The stages map to the GPU one by one. The shared settings ([`blurSettings`](DirBlur.cpp#L1396-L1420)) stay on the CPU: they are computed once per render and passed to the kernels as constants. Linear, Zoom without a holdout and Radial ([`linearRow`](DirBlur.cpp#L868-L904), [`zoom`](DirBlur.cpp#L781-L799), [`radial`](DirBlur.cpp#L819-L844)) are each one pass with one thread per output pixel, reading the Source $n$ times. Their reads are coherent between neighbouring threads, since neighbouring pixels have nearby samples, so they cache well; Linear could also stage a tile of the Source in shared (threadgroup) memory, as every pixel of a row reads the same offsets. The holdout walk ([`zoomWalk`](DirBlur.cpp#L741-L779)) is the poor fit: its length depends on the data, up to $2^{24}$ steps, so the threads of a group diverge, and a group waits for its longest walk. It still runs as a per-pixel loop, with the same guard; only its speed suffers, where many samples are held. Quality adds two passes around the blur: the box means of [`boxMeans`](DirBlur.cpp#L622-L660), one thread per pixel of the small image (or two separable passes for a large $q$), and the bilinear enlargement of [`enlargeRow`](DirBlur.cpp#L999-L1027), one thread per output pixel. So a render is one full-image pass at Quality 1, and three at a higher Quality, with the small image and the small blurred image as the only intermediate buffers, each $q^2$ times smaller than the output. There is no scatter, no reduction, no prefix sum and no FFT, so no atomics, and the result is deterministic.

```mermaid
flowchart LR
    C["CPU: blurSettings()"] --> S{"Quality > 1?"}
    S -- no --> B["blur kernel:<br/>one thread per output pixel"] --> O[output]
    S -- yes --> M["box-mean kernel"] --> B2["blur kernel on the small image"] --> U["enlarge kernel"] --> O
```

Precision needs care in two places. The sums are in double precision ([`Acc`](DirBlur.cpp#L584-L585)), and so are the sample positions. Metal has no double, and double is slow on consumer CUDA and OpenCL devices, so a port works in float. For the positions, float keeps about $2^{-24}$ of the coordinate, about $2.4 \cdot 10^{-4}$ pixel at $x = 4000$: a sample within that of a half-way point may read the other pixel, a difference at the level of rounding that the compatibility tests already allow for. For the sums, adding up to 32768 float samples loses up to about $32768 \cdot 2^{-24} \approx 2 \cdot 10^{-3}$ of the value; a compensated sum, as Kahan (1965) [[1]](#ref-1) describes it, keeps that near one rounding, whatever the number of samples. NaN and infinite values in the Source must go through the sums as they do on the CPU, and the Pixel Aspect of NaN must still give $10^{-6}$, so the kernels must be compiled without fast math: no `--use_fast_math` for CUDA, no `-cl-fast-relaxed-math` or `-cl-finite-math-only` for OpenCL, and fast math turned off in the Metal compile options, where it is on by default.

Of the four APIs, OpenGL matters most for this repository: openfx-misc builds with `OFX_SUPPORTS_OPENGLRENDER`, and OFX has an OpenGL render suite (`kOfxOpenGLRenderSuite`, with `kOfxImageEffectPropOpenGLRenderSupported`, `kOfxImageEffectPropOpenGLEnabled` and the textures that the render action loads with the suite's `clipLoadTexture`, and the `kOfxActionOpenGLContextAttached` and `kOfxActionOpenGLContextDetached` actions to build and free the shaders). The blur is a gather per pixel, so it maps to fragment shaders, with one framebuffer pass per stage; it needs no compute shaders, which matters because macOS stops at OpenGL 4.1, before compute shaders (4.3). The sample loop with its data-dependent length (the holdout walk, a Length set at render time) needs a GLSL version with loops of dynamic bounds, which 3.3 has. The reads must be `texelFetch()` of whole pixels, never filtered texture lookups: the blur reads the nearest pixel with its own rounding ($\lfloor v + 0.5 \rfloor$, halves going up), and the enlargement of Quality is its own bilinear filter with repeated edges, so hardware filtering would change the result. CUDA, Metal and OpenCL (each with its own kernel language: CUDA C++, the Metal Shading Language and OpenCL C) take the same kernels in plain buffers; none of them needs an FFT library or a scan. The kernels are small (a loop of reads and adds, the rounding and the edge rules), so one shared source, written in a C subset with a few macros for the address spaces and the thread index, is realistic for CUDA, Metal and OpenCL; GLSL differs enough (fragment shaders, textures) to be written apart. The API to target first is OpenGL, through the OFX OpenGL suite, as it is the one the repository already builds with and that runs on macOS, Linux and Windows; Metal on macOS and CUDA on NVIDIA devices come next, from the shared kernel source.

The GPU render must stay optional. The OFX 1.5 GPU renders other than OpenGL are announced with properties of the plug-in descriptor, which the host descriptor also carries (upstream OpenFX now also lets an instance change them): `kOfxImageEffectPropCudaRenderSupported` and `kOfxImageEffectPropCudaStreamSupported` (the stream given in `kOfxImageEffectPropCudaStream`), `kOfxImageEffectPropMetalRenderSupported` (the queue in `kOfxImageEffectPropMetalCommandQueue`), and `kOfxImageEffectPropOpenCLRenderSupported` (the queue in `kOfxImageEffectPropOpenCLCommandQueue`); in each render, `kOfxImageEffectPropCudaEnabled`, `kOfxImageEffectPropMetalEnabled` or `kOfxImageEffectPropOpenCLEnabled` says whether the images are device memory. The plug-in keeps `kOfxImageEffectPropCPURenderSupported` (OFX 1.5.1) at "true" and its CPU path, which every host that does not enable a GPU render calls, an OFX 1.4 host included: one that knows none of these properties never sets them, and the plug-in renders on the CPU as now. Natron 2.6 chooses, for each node, among Metal, CUDA, OpenCL and OpenGL from these properties, and falls back to the CPU render. DirBlur has no OpenGL render to reuse or replace, so each API is an addition next to the CPU code, which stays the reference that the GPU renders are compared with.

The effort is medium. The Linear, Zoom and Radial kernels without a holdout come first: they are most of the render time, and the simplest to check against the CPU render with the existing tests. The Quality passes come next, then the holdout walk, which is correct as a loop on the GPU but gains the least. Each API then needs its host-side code (the properties, the queue or stream, the buffers), small once the kernels exist.

## Known differences from the reference host

The reference host's directional blur node has the same parameters, and DirBlur matches its features: the parameters, their defaults and its visible behaviour. Where the two differ, the difference comes from a behaviour of the reference that DirBlur does not reproduce. The compatibility tests record each one as an expected failure, with a passing twin that bounds the difference as measured, where not every compared pixel differs. The behaviours are:

- **Linear, channels that are not blurred.** The reference gives them the value of the format's left-edge pixel on the same row; DirBlur keeps the Source there. With Use Target and Target on Center, the reference outputs that left-edge pixel in every channel; DirBlur outputs the Source.
- **Pixel Aspect 0.** In the reference, a sample that moves horizontally reads column 0. DirBlur uses the limit of a very small Pixel Aspect.
- **Zoom, negative Pixel Offset.** The reference drops the added samples on rows farther from the centre than the pixel's own row, so the result depends on the orientation of the ray. DirBlur keeps every added sample.
- **Zoom, Holdout.** The reference stops the walk on a row, the first row one pixel or more past the centre, so a horizontal ray never stops before the edge of the image. DirBlur stops at the same distances, measured along the ray.
- **Zoom, near the centre.** In the reference, a pixel closer to the centre than one step is its only sample, and Pixel Offset and Holdout do not apply to it. DirBlur treats it like any other pixel.
- **Zoom, on the centre's row.** When the centre is between two pixels, the reference gives the pixel just left of the centre the value of the pixel nearest the centre. DirBlur does not.
- **Radial, on the centre's column.** The reference turns these pixels as if they were $\pi/2$ pixels right of the column, which makes a seam. DirBlur turns them from $\pm 90$ degrees.
- **Quality.** The reference divides a pixel-index centre by $q$, which moves its blur $(q-1)/2$ pixels up and to the right. Its inner step alone moves it by $(q-1)/(2q)$ pixels. With an even $q$, its enlargement also moves the result half a pixel to the right, and it resizes the channels that are not blurred along with the others. DirBlur keeps the blur centred and those channels unchanged.
- **Regions of definition.** The reference's Zoom region is one pixel smaller than the reach of its samples at the bottom left, which cuts its blur there with Samples 2 or more, and its Linear region follows its own rounding. DirBlur's region holds every pixel it fills within the format, so it may be larger; the tests only check that it encloses the reference's. With a negative Length, the reference's Zoom region also takes the length again beyond the reach of the samples; DirBlur's ends where the pixels that can read the Source end, so it is smaller there, and only black pixels are left out. The reference's Radial region is the box of a circle whatever Pixel Aspect is, while its samples lie on an ellipse: at a Pixel Aspect above 1 it is wider than what the samples fill and lower than it, which cuts its blur above and below. DirBlur's is the box of the ellipse.

With few samples, where to place a handful of point samples is a matter of taste rather than of feature. Those cases are judged against a converged render with many samples rather than pixel by pixel.

## References

<a id="ref-1"></a>[1] W. Kahan, "Pracniques: further remarks on reducing truncation errors", Communications of the ACM 8(1):40, 1965. [doi:10.1145/363707.363723](https://doi.org/10.1145/363707.363723)
