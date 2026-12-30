# VectorBlur: motion blur along motion vectors

## TL;DR

VectorBlur gives motion blur to a picture rendered without it, from a second input that holds a motion vector for every pixel. Each pixel of the Source is drawn as a short line segment along its own vector, its colour spread over the pixels that the segment crosses, and each output pixel is the weighted mean of what it receives. Optional stages blur the vector field first, soften the segments, and fill the pixels that nothing reaches.

## Summary

A renderer that writes motion vectors gives, for every pixel, how far the surface seen in that pixel moves during one frame, in pixels. VectorBlur reads two channels of its UV input as that vector, adds a constant vector (UV Offset), divides the sum by an optional alpha channel (UV Alpha, for vectors that are premultiplied), and scales it by Motion Amount. Shutter Offset then places the segment that the pixel sweeps during the shutter: centred on the pixel by default, or starting or ending there.

Blurring a rendered picture along the motion of each of its points, after the render, goes back to Potmesil and Chakravarty (1983) [[1]](#ref-1). Here the blur is a scatter, not a gather. Every pixel of the Source, in turn, adds its colour to the pixels its segment crosses, each with a weight; every output pixel accumulates the weighted colours and the weights it receives, and the result is the ratio of the two (Normalize), or the plain sum without Normalize. A scatter is what makes a moving object smear over a still background while a still object in front of a moving background stays sharp: a pixel spreads only its own colour, along its own motion.

The weights along a segment come from the length of the segment inside each pixel, on the axis the vector follows most, shared between the two pixels of the other axis that the line passes between. Blur Type Gaussian multiplies them by a bell curve centred on the middle of the segment, of width Motion Falloff. Soft Lines spreads every weight over the 3 by 3 pixels around it, which draws a segment three pixels wide. A segment that leaves the format is cut at its edge, and the weights left inside are scaled up so that the pixel keeps its full weight.

Two stages refine this. Blur UV smooths the vector field itself before the colours move, by scattering each vector along itself in the same way, which softens the seams between regions that move differently; Invert UV reverses the direction of that spread. After the scatter, Normalize divides each pixel by the weight it received, and a pixel that received nothing at all (a hole, where neighbouring vectors point away from it) keeps the Source. Around all of this, the region of definition grows by the constant part of the motion, the identity tests skip the render when nothing can move, and the usual mix, mask and channel switches apply last.

## Introduction

The document follows the code in the order a render runs it. It starts with the [pipeline](#the-pipeline) as a whole, then goes through each stage: [reading the vectors](#reading-the-vectors), with UV Alpha, UV Offset, Motion Amount and the MV Presets that set several of these at once; [Blur UV and Invert UV](#blur-uv-and-invert-uv), which run once per render before the threads start; [the segment of a pixel](#the-segment-of-a-pixel) and its weights, which every later stage uses; [the scatter](#the-scatter), with Soft Lines, Blur Inside and the cut at the edges of the format; [normalization and hole fill](#normalization-and-hole-fill), which turn the sums into the output; and [the UVs output](#the-uvs-output). The host-facing actions come next, because they depend on what the render does: [the region of definition and the regions of interest](#the-region-of-definition-and-the-regions-of-interest), then [identity](#identity). The last sections gather what cuts across the stages: [the parameters](#the-parameters) and their effects, [edge cases](#edge-cases), [cost](#cost), [porting to the GPU](#porting-to-the-gpu), and [known differences from the reference host](#known-differences-from-the-reference-host); the [references](#references) close it.

The code links point at the lines of `VectorBlur.cpp` that implement each stage. The figures are drawn by [`doc/figures.py`](doc/figures.py), which computes the weights the way the plug-in does and saves each figure as an SVG file, its source, and as the PNG file shown here; run it with `python3 VectorBlur/doc/figures.py` (it needs `rsvg-convert`, from librsvg) to redraw them.

## The pipeline

Before going into each stage, it helps to see where each one runs. The host calls the render once per output tile; [`setupAndProcess`](VectorBlur.cpp#L1315-L1377) fetches the images, reads the parameters into one settings structure, and starts the processor, which splits the tile into bands of rows, one per thread. Blur UV needs the whole vector field before any band can start, so it runs in [`preProcess`](VectorBlur.cpp#L626-L645), once per render call and on one thread. The graph below shows this order.

```mermaid
flowchart TD
    A[render] --> B[setupAndProcess: fetch Source, UV input, mask, read the params]
    B --> C{Blur UV?}
    C -- Uniform or Linear --> D[blurVectors: blur the vector field of the Source within the format]
    C -- None --> E
    D --> E{Output}
    E -- Result --> F[measureRowReach: how far up and down the segments go]
    E -- UVs --> G
    F --> G[multiThreadProcessImages: one band of rows per thread]
    G -- UVs --> H[uvs: write the vectors]
    G -- Result --> I[scatter: each Source pixel that may reach the band splats its colour]
    I --> J[writeScatterResult: normalize, fill holes, mix and mask]
```

The Result branch is the common case. With Output set to Result, `preProcess` also measures how far the segments reach vertically, so that each band reads only the rows of the Source whose segments may land in it. Each band then scatters into its own accumulator, which needs no locking, and converts the sums into pixels. With Output set to UVs, the bands only write the vectors.

## Reading the vectors

Everything starts from one vector per pixel, so the first stage decides what that vector is. Its inputs are two channels of the UV input, $U$ and $V$ (U Channel and V Channel, in pixels of the full-size image, $U$ in square pixels), an optional third channel $\alpha$ (UV Alpha, the constant 1 by default), and the constant vector $(c_x, c_y)$ of UV Offset. [`VectorChannel::get`](VectorBlur.cpp#L515-L544) reads one channel at a pixel, at any bit depth (integer depths are normalised to $[0, 1]$, as OFX images are), and repeats the edge of the UV image outside its bounds. The channels are found by [`fetchVectorChannels`](VectorBlur.cpp#L1379-L1403), in any plane of the UV input on a host with multiple planes, or among R, G, B, A, 0 and 1 otherwise. Without a UV input the channel choices are ignored: the vectors are 0 and the alpha 1, so only UV Offset can move pixels.

[`rawVector`](VectorBlur.cpp#L682-L704) then forms the vector before Motion Amount:

```math
(u_0, v_0) = \begin{cases} \dfrac{(U + c_x,\; V + c_y)}{\alpha} & \text{if } \alpha > 0, \\[1ex] (0, 0) & \text{otherwise,} \end{cases}
```

and sets it to 0 if either component is not finite, then clamps each component to the range of floats. UV Alpha therefore only unpremultiplies the vectors: a pixel whose alpha is 0 or below does not move, and the colours are never weighted by it. [`splatVector`](VectorBlur.cpp#L833-L846) scales the vector, possibly blurred by the next stage, into pixels of the image being rendered. With Motion Amount $(M_x, M_y)$, render scale $(r_x, r_y)$ and pixel aspect ratio $\rho$ of the Source,

```math
(u, v) = \left(u_0 \, \frac{M_x r_x}{\rho},\; v_0 \, M_y r_y\right),
```

again set to 0 if not finite. The division by $\rho$ converts the square-pixel $U$ into pixels of the image. These scale factors are computed once per render by [`renderSettings`](VectorBlur.cpp#L1477-L1505).

MV Presets is a shortcut, not a stage: choosing a renderer's convention in it sets Blur UV, both values of UV Offset, Soft Lines and Normalize at once, and checks Blur Inside, from the table [`kPresetValues`](VectorBlur.cpp#L248-L257) applied in [`changedParam`](VectorBlur.cpp#L1811-L1835). The V-Ray Velocity preset, for example, sets UV Offset to $(-0.5, -0.5)$, which subtracts 0.5 from each component of every vector, with Soft Lines on and Normalize off. The preset itself is not used by the render.

## Blur UV and Invert UV

With one vector per pixel, the colours could move right away, but a vector field from a renderer changes abruptly at the edges of objects, and a blur that follows it exactly shows a hard seam where a moving object meets a still one. Blur UV, when it is Uniform or Linear, smooths the field first: [`blurVectors`](VectorBlur.cpp#L730-L772) scatters each pixel's vector along itself, with the same segments as the colours (described in the [next section](#the-segment-of-a-pixel)), and gives each pixel the weighted mean of the vectors it receives, or its own vector if it receives none.

Three details make this field the one the blur uses. The vectors are spread before Motion Amount, in pixels of the rendered image with $U$ divided by $\rho$ as in the blur (scaled by $r_x / \rho$ and $r_y$, not by Motion Amount), so that the field follows the same geometry for the result and the UVs output. [`blurUVTaps`](VectorBlur.cpp#L774-L791) chooses the weights: Uniform uses the plain segment weights, which sum to 1; Linear uses weights that fall from 1 at the pixel to 0 at the far end of the segment (see [`linearTaps`](VectorBlur.cpp#L384-L417)), which do not sum to 1, so that a pixel's own vector counts more than those of far pixels. And [`spreadVector`](VectorBlur.cpp#L793-L820), with Soft Lines, spreads each weight over the 3 by 3 pixels around it, those of still pixels included whatever Blur Inside says (Blur Inside applies to the colours only).

Invert UV reverses the direction in which each vector is spread, over $-(u, v)$ times the part of the shutter that Shutter Offset gives, while the vector keeps its value. The blur of the colours keeps its direction; only the field changes. At the default Shutter Offset of $-0.5$ the segments are centred on their pixels and the reversal changes nothing.

The field is computed over the Source within the format, once per render call, on one thread (the bands of the next stages need vectors from rows they do not own). It is stored as floats, row by row, and [`uvVector`](VectorBlur.cpp#L706-L721) returns it inside its bounds and the raw vector elsewhere.

## The segment of a pixel

Every stage so far and every stage after depends on one question: which pixels does the segment of a vector cross, and with what weight? A pixel at the origin, with vector $(u, v)$ in pixels, sweeps during the shutter the segment from $t_0 (u, v)$ to $t_1 (u, v)$, where $t_0 = o$ is Shutter Offset and $t_1 = o + 1$; at the default $o = -0.5$ the segment is centred on the pixel, at $o = 0$ it starts there, at $o = -1$ it ends there.

[`segment`](VectorBlur.cpp#L324-L340) measures that segment along its main axis, the axis the vector follows most ($x$ when $|u| \ge |v|$). Call $a$ the component of the vector along the main axis and $b$ the other one. Along the main axis the segment covers $[m_0, m_1]$ with

```math
m_0 = \max\!\big(\min(t_0 a, t_1 a),\, -R\big), \qquad m_1 = \min\!\big(\max(t_0 a, t_1 a),\, R\big),
```

where the reach $R$ is the width plus the height of the Source in pixels, plus 2, at most $10^5$ (a longer segment adds nothing). On the other axis the line moves by the slope $\kappa = b / a$ per pixel ($|\kappa| \le 1$; $\kappa = 0$ when $a = 0$).

[`forEachCoveredPixel`](VectorBlur.cpp#L420-L442) walks the pixels $k$ of the main axis from $\lfloor m_0 + \tfrac12 \rfloor$ to $\lceil m_1 - \tfrac12 \rceil$. In pixel $k$ the segment is

```math
\ell_k = \min\!\big(m_1, k + \tfrac12\big) - \max\!\big(m_0, k - \tfrac12\big)
```

long. On the other axis the line is at $\kappa k$, between the pixels $j_0 = \lfloor \kappa k \rfloor$ and $j_0 + 1$; with $f = \kappa k - j_0$, the first gets $\ell_k (1 - f)$ and the second $\ell_k f$. This is a line drawn with antialiasing along the minor axis, and its weights add up to the length of the segment.

[`tapsFrom`](VectorBlur.cpp#L350-L382) turns these into the taps of the blur. For Blur Type Uniform they are used as they are. For Gaussian, [`weighByGaussian`](VectorBlur.cpp#L455-L478) multiplies each tap at $(k, j)$ (main axis, other axis) by

```math
\exp\!\left(-\frac{(k - c)^2 + (j - \kappa c)^2}{2 \sigma^2}\right), \qquad c = \frac{m_0 + m_1}{2}, \qquad \sigma = F \cdot \frac{m_1 - m_0}{2} \sqrt{1 + \kappa^2},
```

where $F$ is Motion Falloff and $\sigma$ is therefore $F$ times half the length of the segment, measured along the line. The gaussian is taken relative to its largest value on the taps, so that a short segment far from its pixel does not underflow to zero. Motion Falloff is at least 0.08, but a segment shorter than about $10^{-8}$ pixel still has a gaussian of no width: when $\sigma$ is not above $10^{-9}$, [`middleTap`](VectorBlur.cpp#L444-L453) puts all the weight on the pixel at the middle of the segment. Finally [`normalizeTaps`](VectorBlur.cpp#L480-L503) divides the weights by their sum, so that every moving pixel brings a total weight of 1, and drops the gaussian taps lighter than $10^{-7}$. A segment of no length, or one whose weights sum to 0, is a single tap of weight 1 on the pixel itself: a still pixel.

Blur UV Linear uses its own taps, from [`linearTaps`](VectorBlur.cpp#L384-L417): the same pixels, with each weight multiplied by $1 - d / D$, where $d$ is the distance from the tap to the pixel and $`D = \max(|t_0|, |t_1|) \cdot \|(u, v)\|`$ is the distance from the pixel to the far end of the segment, keeping only positive weights. A segment shorter than one pixel is read as the pixel itself, one pixel long, so that the weights change continuously from a still pixel (weight 1 on itself) to a moving one.

The figure below shows the three kinds of taps for the vector $(5.2, 2.0)$ at the default Shutter Offset. Each square is a pixel, shaded by its weight relative to the largest in its panel; the red square is the pixel whose vector it is, and the orange line is its segment.

![The taps of the vector (5.2, 2.0): Uniform, Gaussian and Blur UV Linear](doc/taps.png)

In the Uniform panel, each column of pixels along $x$ carries about $1/5.2$ of the weight, split between two rows where the line passes between them; the end columns carry less because the segment covers only part of them. The Gaussian panel puts about half the weight on the centre pixel at the default Motion Falloff of 0.33. The Linear panel, used only by Blur UV, is not normalized: its centre weight is 1 and the others fall towards the ends.

## The scatter

With the taps of a vector known, the colours can move. [`scatter`](VectorBlur.cpp#L1019-L1049) runs once per band of rows (the render window of one thread). It visits every pixel of the Source within the format whose row may reach the band (the rows that [`measureRowReach`](VectorBlur.cpp#L654-L672) found in `preProcess`), skips those whose segment cannot reach the band at all ([`reachesWindow`](VectorBlur.cpp#L1051-L1068)), and lets each of the others add its colour to the band's accumulator through [`splatPixel`](VectorBlur.cpp#L1070-L1110). The accumulator holds, for every pixel of the band, the weighted sum of the colour components and the sum of the weights.

The graph below follows one Source pixel through `splatPixel`.

```mermaid
flowchart TD
    A[Source pixel p, colour C, vector u v] --> B[taps of the segment: Uniform or Gaussian, sum 1]
    B --> C{segment leaves the format?}
    C -- yes --> D[edgeCut: drop the part beyond the edge, scale the rest up]
    C -- no --> E
    D --> E{Soft Lines, and p moves or Blur Inside?}
    E -- yes --> F[each tap over the 3 by 3 pixels around it, a ninth each]
    E -- no --> G[each tap on its pixel]
    F --> H[add w times C and w to each target pixel in the band]
    G --> H
```

Two things in this graph need a word. The cut at the edges of the format comes from [`edgeCut`](VectorBlur.cpp#L870-L929): only the pixels within the format move, so a segment that crosses an edge of the format would carry part of its weight into pixels that are not drawn and leave its own region darker. The cut finds, along the main axis, the interval where the line stays within the format on both axes; with $w_i$ the weight of tap $i$ and $\phi_i$ the fraction of its piece of segment that lies within the cut, each tap is multiplied by $\phi_i$, and all taps by $\sum_i w_i / \sum_i w_i \phi_i$, so that the weights left still sum to 1. Soft Lines, tested by [`spreads`](VectorBlur.cpp#L299-L305), draws the segment three pixels wide: each tap goes to the 3 by 3 pixels around it with a ninth of its weight. A still pixel is spread too only with Blur Inside, which gives a slight blur inside still regions; without it, still pixels stay sharp.

The figure below shows the Uniform taps of the previous figure without and with Soft Lines.

![The taps of the vector (5.2, 2.0) without and with Soft Lines](doc/soft-lines.png)

The total weight is the same in both panels; Soft Lines only spreads it, which hides the stair steps of a thin line and the gaps between the segments of neighbouring pixels whose vectors differ.

## Normalization and hole fill

Once every Source pixel that can reach the band has been splatted, each pixel of the band holds a sum of weighted colours $S$ and a sum of weights $W$, and [`writeScatterResult`](VectorBlur.cpp#L1112-L1142) turns them into the output. This is where Normalize and the hole fill act, and they decide how the result looks wherever motion is uneven.

A pixel of the format outside the Source counts as a still black pixel: it adds 1 to $W$ and nothing to $S$, so the blur fades to black at the edge of a Source smaller than the format, as if the Source were padded with black. With Normalize, the output is $S / W$ wherever $`W \gt 0`$: the mean of the colours that landed on the pixel. A pixel that received no weight at all, inside the format, is a hole and keeps the Source. Without Normalize, the output is $S$ itself: every moving pixel brings a total weight of 1, so brightness is conserved overall, but a pixel that receives little is darker and one that receives a lot is brighter, and a hole is black. The mix with the Source, the mask and the channels that are not processed come last, as in the other filters.

The graph below shows the decision for one output pixel.

```mermaid
flowchart TD
    A[output pixel: sums S and W] --> B{in the format but outside the Source?}
    B -- yes --> C[W += 1: a still black pixel]
    B -- no --> D
    C --> D{Normalize?}
    D -- no --> E[output S]
    D -- yes --> F{W > 0?}
    F -- yes --> G[output S / W]
    F -- no --> H{in the format?}
    H -- yes --> I[hole: output the Source]
    H -- no --> J[output 0]
    E --> K[mix, mask, unprocessed channels]
    G --> K
    I --> K
    J --> K
```

Holes are rarer than they sound. A segment that contains its own pixel always gives that pixel some weight, and the segment does so whenever Shutter Offset is between $-1$ and $0$, with Blur Type Uniform. Holes appear when the segments leave their own pixels: at a Shutter Offset outside $[-1, 0]$, or with a narrow Gaussian at an offset that puts the pixel at the end of the segment, where the vectors of neighbouring pixels point apart.

The figure below shows both cases on one row of 16 pixels, with each row of bars giving the Source, the weight $W$ each pixel receives, and the output with and without Normalize.

![One row of pixels: a moving object over a still background, and vectors that point apart](doc/scatter-1d.png)

In (a), an object four pixels wide (value 1) moves four pixels to the right over a still background (value 0.2), with centred segments. The background pixels next to the object receive their own weight 1 plus part of the object's, so with Normalize they become a mix of the two, and the object smears over the background on both sides; without Normalize the same sums are not divided, and the object's pixels, which no longer receive their own full weight, get darker while the pixels it moves over get brighter. In (b), the left half moves four pixels to the left and the right half four pixels to the right, at Shutter Offset 0 with a Gaussian of Motion Falloff 0.08, so each pixel sends nearly all its weight two pixels away. The four pixels in the middle receive nothing (orange): with Normalize they keep the Source, without it they are black.

## The UVs output

The scatter is the usual output, but checking the vectors often matters more than the blur itself, so Output can show them instead. [`uvs`](VectorBlur.cpp#L990-L1013) writes, for every pixel, the vector the blur uses before Motion Amount, $(u_0, v_0)$ (blurred by Blur UV if it is on), in the first two components and 0 in the others, then applies the mix, the mask and the unprocessed channels as the result does. Because the field is computed with the same geometry for both outputs ($U$ divided by $\rho$), the UVs output is exactly the field the blur reads.

## The region of definition and the regions of interest

The render needs to know which pixels it can draw, and the host needs to know which pixels to ask for; both follow from the scatter above. [`getRegionsOfInterest`](VectorBlur.cpp#L1628-L1647) asks for the whole Source and the same region of the UV input, because the vectors are not known before the render and any pixel of the Source may reach any output pixel.

[`getRoD`](VectorBlur.cpp#L1704-L1781) computes the region of definition. The UV input can move pixels anywhere, so its vectors cannot grow the region before the render; what can is the constant part of the motion, UV Offset, and Grow RoD, which the user sets when the vectors move pixels out of the Source. With the move of UV Offset in pixels $`(\delta_x, \delta_y) = (c_x M_x / \rho,\; c_y M_y)`$, each side of the Source moves by $`(o + \tfrac12)\,\delta`$ and grows outwards by $\tfrac12 |\delta|$ plus Grow RoD (in square pixels) plus one pixel for Soft Lines (when anything moves, or with Blur Inside). [`growSide`](VectorBlur.cpp#L1658-L1684) rounds each side outwards, the low sides down and the high sides up, so that the region never cuts the blur. When the total growth is negative (a negative Grow RoD larger than the rest), each side moves in by it instead, and the move of UV Offset does not apply. When the Source covers the format, UV Offset does not grow it, since the pixels outside the format do not move.

The format bounds the result, because only the pixels within it move: [`clampSide`](VectorBlur.cpp#L1686-L1702) keeps each side within the format, unless the mix or a mask lets the Source show through beyond it. A Source entirely outside the format draws nothing, so its region is empty, or the Source's own where the mix or the mask lets it through. The output with Output set to UVs has the Source's region.

## Identity

The last of the host-facing actions saves whole renders. [`isIdentity`](VectorBlur.cpp#L1585-L1626) returns the Source when no channel is processed or the mix is 0; when nothing can move (on each axis, Motion Amount is 0, or there is neither a UV input nor a UV Offset; see [`somethingMoves`](VectorBlur.cpp#L1264-L1273)) and the region of definition is the Source's; and when the mask excludes the render window. Apart from the first case, it never returns the Source for the UVs output, nor with Soft Lines and Blur Inside, which spread still pixels too.

## The parameters

The stages above use the parameters in the order the panel shows them. This list gathers them with their effects, for reference, in the panel's order.

- **R, G, B, A**: the usual channel switches (first on the panel).
- **U Channel, V Channel**: the channels of the UV input that hold the vector (red and green by default), in pixels of the full-size image ($U$ in square pixels).
- **MV Presets**: sets Blur UV, UV Offset, Soft Lines, Normalize and Blur Inside to a renderer's convention.
- **Output**: Result (the blur) or UVs (the vectors before Motion Amount).
- **Blur UV**: None (the default), Uniform or Linear: smooths the vector field before the blur.
- **Invert UV**: Blur UV spreads each vector the other way along itself; no effect at Shutter Offset $-0.5$.
- **UV Offset**: a vector added to every vector (before UV Alpha and Motion Amount), $(0, 0)$ by default; grows the region of definition.
- **UV Alpha**: the channel the vectors are premultiplied by; they are divided by it, and a pixel where it is 0 or below does not move. The constant 1 (the default) changes nothing.
- **Blur Type**: Uniform or Gaussian (the default) weights along the segment.
- **Motion Amount**: the scale of the vectors on each axis, the length of the blur in vectors; 0 by default, so that the node does nothing until it is set.
- **Motion Falloff**: the width of the Gaussian, in half lengths of the segment (0.33 by default).
- **Shutter Offset**: where the segment is along the vector ($-0.5$ centred, $0$ starting at the pixel, $-1$ ending there).
- **Grow RoD**: an extra growth of the region of definition, in square pixels on each side; negative to shrink it.
- **Soft Lines**: draws the segments three pixels wide (off by default).
- **Blur Inside**: with Soft Lines, spreads the still pixels too (on by default).
- **Normalize**: divides each pixel by the weight it received, and keeps the Source in the holes (on by default).
- **Mix, Mask**: the usual mix with the Source, and mask, with Invert Mask and Fringe, which applies the blur only at the soft edge of the mask (last on the panel).

## Edge cases

The stages above have been described for ordinary vectors and images; these are the cases at their limits, and what each stage does with them.

**Zero and short vectors.** A vector of length 0 gives a single tap of weight 1 on its own pixel, so a still pixel is copied unchanged (spread over 3 by 3 pixels only with Soft Lines and Blur Inside). A vector shorter than a pixel gives fractional taps on its own pixel and a neighbour, a slight blur that grows continuously with its length. Blur UV Linear reads a segment shorter than a pixel as the pixel itself.

**Long vectors.** The segment is clipped to the reach $R$ along its main axis, so a huge vector cannot cost more than the size of the Source. The bands read only the rows within reach of their pixels, so very long vertical vectors make each band read more rows.

**The edges of the format and of the Source.** Segments are cut at the edges of the format and renormalised, so the pixels next to an edge keep their brightness. The pixels of the format outside the Source are still and black, so the blur fades out towards a Source smaller than the format. Outside the format nothing moves: the output there is empty, or the Source through the mix.

**Alpha and premultiplication.** The Source is blurred channel by channel, alpha included, without unpremultiplying: a premultiplied Source gives correct edges, as colours and alpha blur together. UV Alpha concerns the vectors only.

**NaN and infinity.** A vector that is not finite, after the division by UV Alpha or after Motion Amount, is set to 0 and the pixel stays still. A colour that is not finite in the Source is not filtered: it spreads to every pixel its segment reaches, as in the other blurs.

**Bit depths and components.** The Source and the output share their depth and components (1 to 4); the UV input is asked for as float. On a host that gives every clip one depth, an 8- or 16-bit UV input is read normalised to $[0, 1]$, which can only hold small positive vectors.

## Cost

The edge cases above set the bounds; within them, the cost is dominated by the length of the vectors. Let $N$ be the number of pixels of the Source within the format and $L$ the mean length of the segments in pixels.

The scatter costs $O(L)$ per Source pixel for the taps, times 9 with Soft Lines, plus $O(L)$ for a segment cut at the edges. Each band visits every pixel of the rows that may reach it, so with bands of height $h$ and a vertical reach of $r$ rows (up and down together), the total is about $`N \,(1 + r / h)`$ pixel visits, of which only those that reach the band compute taps. Each band keeps one accumulator of $n + 1$ doubles per pixel of its window, for $n$ components.

Blur UV adds $O(N L)$ on one thread, once per render call, over the whole Source within the format, and keeps five doubles per pixel while it runs, then two floats per pixel for the field. On a large image with long vectors this is the slowest stage, since it does not use the threads; it is also repeated for every tile when the host renders in tiles.

## Porting to the GPU

The [cost](#cost) above is spent in two loops that run over every pixel of the Source, the scatter and Blur UV, and both are the kind of work a GPU does well: many small, independent computations of taps and weights, with little branching. A port is possible and worth it for large images and long vectors, where the CPU cost grows as $N L$. It is not a direct translation, though, because both loops are scatters: a Source pixel writes into the pixels its segment crosses, and on a GPU many threads would write to the same output pixel at once. The plan below keeps the plug-in's results and changes how they are computed.

**Reading the vectors** ([`rawVector`](VectorBlur.cpp#L682-L704), [`splatVector`](VectorBlur.cpp#L833-L846)) is a per-pixel map: one thread per pixel reads $U$, $V$ and $\alpha$ and writes $(u, v)$ to a buffer of two floats per pixel. It is one full-image pass, and it can be fused into the first kernel that needs the vectors.

**Blur UV** ([`blurVectors`](VectorBlur.cpp#L730-L772)) is a scatter of each vector along itself, which today runs on one thread. On a GPU it is the same problem as the scatter of the colours, on two components plus a weight, and it takes the same approach (below). It is the stage that gains the most, since it uses no threads at all on the CPU. It needs the whole field before the colour scatter can start, so it stays a separate pass with its own output buffer: two floats per pixel, plus the three running sums while it runs.

**The scatter** ([`scatter`](VectorBlur.cpp#L1019-L1049), [`splatPixel`](VectorBlur.cpp#L1070-L1110)) can be ported in two ways. The direct one keeps one thread per Source pixel, computes its taps ([`tapsFrom`](VectorBlur.cpp#L350-L382), [`edgeCut`](VectorBlur.cpp#L870-L929), the 3 by 3 spread of Soft Lines) and adds $w C$ and $w$ to an accumulator image with atomic float additions. It is simple, but atomics on one pixel serialise where many segments meet, and floating-point additions in an order that changes from run to run give results that differ in the last bits between two renders of the same frame. The other way is a gather rewrite: one thread per output pixel visits the Source pixels whose segments may reach it, within the reach that [`measureRowReach`](VectorBlur.cpp#L654-L672) measures (and its horizontal twin), and adds their contributions in a fixed order. It needs no atomics and is deterministic, but each thread recomputes the taps of every candidate segment, so it costs more arithmetic when the vectors are long; a tiled version that loads the candidate Source pixels and their vectors into shared (threadgroup) memory once per tile of output pixels recovers most of that. Real-time renderers blur with such a gather, over a neighbourhood bounded by the largest vector in each tile of pixels, as McGuire, Hennessy, Bukowski and Osman (2012) [[2]](#ref-2) do. The gather rewrite is the better default, because a render that changes from one run to the next breaks caching and the tests. The accumulator is $n + 1$ values per pixel, as on the CPU, and a third full-image pass, [`writeScatterResult`](VectorBlur.cpp#L1112-L1142), is again a per-pixel map that divides, fills the holes and applies the mix and the mask; it can be fused into the end of the gather kernel.

The data flow on the GPU is then the following, for any of the APIs.

```mermaid
flowchart LR
    A[UV input] --> B[vectors: one thread per pixel]
    B --> C{Blur UV?}
    C -- yes --> D[blurred field: gather, one thread per pixel]
    C -- no --> E
    D --> E[colour gather: one thread per output pixel, tiles in shared memory]
    F[Source] --> E
    E --> G[normalize, hole fill, mix and mask, fused]
    G --> H[Output]
```

That is three or four full-image passes (vectors, Blur UV, gather with its end fused), with two intermediate buffers: the vector field and the blurred field.

**Precision and determinism.** The CPU code computes the segments, the weights and the sums in double. Metal has no double, and double is slow on consumer CUDA and OpenCL devices, so the port computes in float. The weights of one segment are normalised to a sum of 1 and are short sums, so float holds them well; the accumulator of a pixel sums at most a few hundred contributions, where float round-off is a few units in the last place, within the tolerance of the tests. The gaussian is already taken relative to its largest value on the taps, which keeps it from underflowing in float, and the threshold of $10^{-7}$ below which [`normalizeTaps`](VectorBlur.cpp#L480-L503) drops a tap still applies in float. The non-finite vectors that [`rawVector`](VectorBlur.cpp#L682-L704) and [`splatVector`](VectorBlur.cpp#L833-L846) set to 0 rely on `isfinite`: GPU compilers in fast-math mode assume there is no NaN or infinity and may remove those tests, so the kernels must be built without it (no `-use_fast_math` for CUDA's nvcc, `-fno-fast-math` for Metal, no `-cl-fast-relaxed-math` or `-cl-finite-math-only` for OpenCL). The atomic version of the scatter is not deterministic, as said above; the gather is, as long as each thread visits its candidates in a fixed order.

**CUDA, Metal, OpenCL and OpenGL.** The plug-in needs no FFT and no library: only arithmetic, `exp`, loads and stores. It reads the Source and the vectors at whole pixels and computes its own weights, so it must not use hardware texture filtering, whose bilinear weights have a few bits of precision and would change the result: plain buffer reads, or texture reads with nearest filtering at pixel centres, are what it needs. CUDA C++, the Metal Shading Language and OpenCL C are all close to C, and with the tap computations written as plain functions of floats, one kernel source with a few macros for the address spaces, the thread index and the atomics (if used) is realistic; Metal's lack of double is not a constraint, since the port computes in float everywhere. OpenGL is the odd one out, and the one that matters most here. Its render path gives the plug-in textures and a framebuffer, and the portable way to compute is a fragment shader, one fragment per output pixel, which writes only its own pixel. That is exactly the gather rewrite: the vector pass, Blur UV and the colour gather each become one draw into a floating-point texture (two or four 32-bit float channels), the next pass reading the previous one's texture, and none needs a reduction or an FFT. The atomic scatter, on the other hand, needs image load and store or compute shaders (OpenGL 4.2 and 4.3), which macOS does not have, since its OpenGL stops at 4.1; with the gather, a fragment shader of GLSL 1.20 with floating-point textures (`GL_ARB_texture_float`) is enough on all three platforms, reading the textures with nearest filtering at pixel centres (`texture2DRect` or `texture2D`, for the target that `kOfxImageEffectPropOpenGLTextureTarget` gives, often `GL_TEXTURE_RECTANGLE`). GLSL 3.30, with `texelFetch`, would need a core-profile context, which a host's context need not be on macOS. The GLSL source would be a second copy of the kernels, as GLSL is not C, but the tap functions are short enough to keep in step with a shared test. For this plug-in, OpenGL is the API to target first: openfx-misc already builds with OpenGL render support (Shadertoy uses it), Natron renders OFX plug-ins with it, and it runs on Linux, Windows and macOS. CUDA and Metal come next, from one shared source, for hosts that pass buffers and have no OpenGL render, such as DaVinci Resolve.

**OFX integration.** OFX 1.4 already has the OpenGL render suite (`kOfxOpenGLRenderSuite`): a plug-in sets `kOfxImageEffectPropOpenGLRenderSupported` to "true", the host attaches a context with `kOfxActionOpenGLContextAttached` (and `kOfxActionOpenGLContextDetached`), and in a render action with `kOfxImageEffectPropOpenGLEnabled` set it loads each image as a texture (`clipLoadTexture`, which gives `kOfxImageEffectPropOpenGLTextureIndex` and `kOfxImageEffectPropOpenGLTextureTarget`) and renders into the bound framebuffer. OFX 1.5 adds the buffer paths in `ofxGPURender.h`. A plug-in declares each one on its descriptor with `kOfxImageEffectPropCudaRenderSupported`, `kOfxImageEffectPropMetalRenderSupported` or `kOfxImageEffectPropOpenCLRenderSupported`; in each render action the host says which one it uses with `kOfxImageEffectPropCudaEnabled`, `kOfxImageEffectPropMetalEnabled` or `kOfxImageEffectPropOpenCLEnabled`, and then `kOfxImagePropData` of each image is a device pointer (a CUDA pointer, an `id<MTLBuffer>` or a `cl_mem`), stored bottom-up as CPU images are. The queue to enqueue the work on comes in `kOfxImageEffectPropCudaStream` (when both sides set `kOfxImageEffectPropCudaStreamSupported`), `kOfxImageEffectPropMetalCommandQueue` or `kOfxImageEffectPropOpenCLCommandQueue`, and the plug-in returns without waiting for the work to finish. `kOfxImageEffectPropCPURenderSupported` (OFX 1.5.1) stays "true": the CPU path remains the fallback, used whenever the host enables none of the GPU paths, as on every OFX 1.4 host without OpenGL render. Natron renders OFX plug-ins with OpenGL, and its 2.6 branch also with OpenCL, Metal and CUDA, so each of the four paths can be tested in Natron. The plug-in has no OpenGL render today, so a port adds one rather than extending it, and the CPU render stays as it is.

**Effort and order.** The port is a medium-sized task. The order that gives results early is: first the vectors and the colour gather without Soft Lines, Blur UV or the edge cut (the default render path), checked against the CPU results at a float tolerance; then Soft Lines, the edge cut and the hole fill; then Blur UV, which reuses the gather; and last the UVs output, which is a copy of the field. OpenGL first, with fragment shaders, then CUDA and Metal from one shared kernel source, and OpenCL from the same source if a host needs it.

## Known differences from the reference host

The plug-in follows the parameters and visible behaviour of the reference host's vector blur, but not its defects or rules that contradict its own documentation. Where the results differ, the plug-in does the following.

- **Holes.** With Normalize, a pixel that receives no weight keeps the Source; in the reference host it is 0. At Shutter Offsets beyond the slider's range, where a pixel receives only the far tails of gaussians, the two also weigh those tails differently.
- **The cut at the edges of the format.** The plug-in cuts a segment at the edges of the format, alike at the four edges, and renormalises what is left to a total weight of 1. The reference host's results behave as if segments were cut 1.5 pixels beyond each edge; past the right and top edges, the weights left inside a segment that lies mostly beyond the cut sum to less than 1, and the left and bottom edges are weighed asymmetrically.
- **Blur UV Linear for short vectors.** The plug-in reads a vector shorter than one pixel as one pixel long, so the weights change continuously from a still pixel to a moving one. The reference host's results match the pixel's own weight increased by 1 while the segment is shorter than a pixel, so they jump when the length crosses one pixel.
- **Rounding of the region of definition.** The plug-in rounds each exact side outwards. The reference host's sides are where rounding the move of UV Offset to the nearest integer and the growth up, separately, would put them, which can be one pixel further in.
- **A Source entirely outside the format.** The plug-in's region of definition is empty, as nothing is drawn, or the Source where the mix lets it through. The reference host's region is the row or column of the format next to the Source.
- **Blur UV with the UVs output.** The plug-in spreads the vectors with $U$ divided by $\rho$, as in the blur, for the result and the UVs output alike, so the UVs output is the field the blur uses. The reference host's UVs output matches vectors spread without that division, while its result matches the plug-in's, so the two differ at a non-square pixel aspect ratio.
- **MV Presets from unequal UV Offset values.** The plug-in's presets set both values of UV Offset. In the reference host, a preset changes both values only while they are equal, and only the second otherwise.
- **The edges of the Source.** The plug-in moves every pixel alike. In the reference host's results, the outermost columns and rows of the Source stay in place along their axis, which fills the band that inward vectors leave empty but draws a sharp line along the edges while the inside blurs.
- **UV Alpha.** The plug-in only divides the vectors by the alpha. The reference host's results are those of colours weighted by the alpha too: they are multiplied by the alpha even when nothing moves, and the constant 0 gives black.
- **Blur UV at a Shutter Offset other than $-0.5$.** The plug-in always blurs the colours along the blurred vectors; Invert UV only reverses the direction in which Blur UV spreads them. The reference host's results match a blur of the colours along the opposite of the blurred vectors, and along them with Invert UV; its Linear results at other offsets differ further.

## References

<a id="ref-1"></a>[1] M. Potmesil, I. Chakravarty, "Modeling motion blur in computer-generated images", ACM SIGGRAPH Computer Graphics 17(3), 1983. https://doi.org/10.1145/964967.801169

<a id="ref-2"></a>[2] M. McGuire, P. Hennessy, M. Bukowski, B. Osman, "A reconstruction filter for plausible motion blur", Proceedings of the ACM SIGGRAPH Symposium on Interactive 3D Graphics and Games (I3D), 2012. https://doi.org/10.1145/2159616.2159639
