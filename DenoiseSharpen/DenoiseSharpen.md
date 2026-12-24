# DenoiseSharpen: wavelet denoising and sharpening

## TL;DR

DenoiseSharpen removes noise by decomposing each channel into "a trous" wavelet levels and
soft-thresholding the detail coefficients of each level with a BayesShrink threshold. The threshold
comes from noise levels that a one-click analysis of a flat region measures. Sharpening boosts the
denoised details of the levels around a chosen size, and the image is rebuilt as the sum of what
the levels keep.

## Summary

The plug-in works on one channel at a time, in a colour model where noise is easier to separate
from the picture: Y'CbCr by default, or L\*a\*b\*, R'G'B' or linear RGB. Each channel is split by
the undecimated "a trous" wavelet transform into up to five detail images (levels 0 to 4, from the
finest to the coarsest) and a smooth residual. Each level holds the details of one band of
frequencies, and the image is exactly the sum of the details and the residual.

Noise is described by four numbers per channel, its standard deviation in four frequency bands
(High, Medium, Low and Very Low). The plug-in knows how a white Gaussian noise of unit standard
deviation shows up in each wavelet level, so it can predict the noise variance at each level from
these four numbers. Comparing that variance with the variance of the detail coefficients gives an
estimate of the signal at that level, and the BayesShrink rule turns the two into a threshold. Each
coefficient is then shrunk towards zero by the threshold (soft thresholding). The signal variance
is measured either over the whole image or, with Adaptive Radius above 0 (the default), in a window
around each pixel, so that textured areas keep their details while flat areas are smoothed more.

Sharpening reuses the same decomposition: the coefficients that survive the threshold are amplified
by a weight that peaks at the level matching Sharpen Size, so the boost acts on details and not on
noise. The result is rebuilt by summing the shrunk (and sharpened) details and the residual,
converted back to RGB, and mixed with the source through the mask.

The noise levels themselves come from the analysis. On the Analyze Noise Levels button, the plug-in
decomposes a region of the source (or of the AnalysisSource input, restricted to the AnalysisMask
if one is connected) and measures the noise of each level with the median absolute deviation, a
robust estimator that ignores a few large coefficients. It then subtracts the contribution of the
finer bands to get the noise of each band. It also warns when the region does not look like noise
alone, that is, when it is clipped or holds visible details. The analysis locks the parameters, and
the plug-in only processes images once they are locked.

## Introduction

This document follows the code. It first shows the whole pipeline, then gives one section per
stage, in the order in which a render runs them. The colour model conversion comes first, because
every later stage works on its channels. The wavelet decomposition follows, since it produces the
coefficients that the next stages work on. Then come the noise model and its thresholds, the
shrinkage, the sharpening, and the reconstruction. The output stage, which goes back to RGB and
applies the mask and mix, closes the render. The noise analysis comes after the render stages: it
runs separately (on a button), but it reuses the decomposition and feeds the thresholds, so it
reads best once those are known. The last sections cover the edge cases (render scale, small
images, alpha, byte images, extreme parameters), the cost of the algorithm, how it would run on a
GPU, and how the plug-in compares with the reference host. The figures are drawn as SVG by [`doc/figures.py`](doc/figures.py), a
standard-library Python script, which also renders them to the PNG files shown here (with
`rsvg-convert`). In the diagram, $\ell$ is the wavelet level, from 0 (the finest)
to $L$ (the coarsest computed level).

```mermaid
flowchart LR
    src[Source] --> unp[unpremultiply]
    unp --> cm[1. colour model]
    cm --> ch{{each processed channel}}
    ch --> dec[2. wavelet level ℓ]
    dec --> thr[3. noise variance and threshold]
    thr --> shr[4. shrinkage]
    shr --> sh[5. sharpening]
    sh --> rec[6. sum of the levels]
    dec -- smoothed image --> dec
    rec --> out[7. back to RGB, premultiply, mask, mix]
    out --> dst[Output]
    ana[Analyze Noise Levels] -. noise levels .-> thr
```

The render starts by unpremultiplying the source and converting it to the colour model
([`extractChannels`](DenoiseSharpen.cpp#L2863-L2905)). Each processed channel then goes through
the wavelet loop of [`wavelet_denoise`](DenoiseSharpen.cpp#L2431-L2532), which runs stages 2 to 6
level by level, feeding the smoothed image of one level into the next. Finally
[`writeOutput`](DenoiseSharpen.cpp#L2928-L3027) converts back and mixes the result with the source.
The analysis is the dotted branch: it only sets the noise levels that stage 3 reads.

Before the first stage, [`setup`](DenoiseSharpen.cpp#L2760-L2861) reads the parameters and
computes the source window. Each level smooths with taps up to $`q\,2^\ell`$ pixels away, where $q$
is 2 for the B3 spline filter and 1 for the linear one, so the coefficients of the last level $L$
at this render scale depend on the source within $`q\,(2^{L+1} - 1)`$ pixels. The adaptive threshold
(section 4) looks at a window of $`(R + q)\,2^L`$ pixels around each pixel at that level, where $R$ is
the Adaptive Radius. So the render reads a border of
$`\max\left((R + q)\,2^{L+1} - 1,\; (R + 3q)\,2^L - q\right)`$ pixels around the render window
([`borderSize`](DenoiseSharpen.cpp#L2665-L2679), through
[`renderBorder`](DenoiseSharpen.cpp#L2681-L2693)), the second term only with $`R \gt 0`$; the first is
the larger one except with the B3 filter and $R = 1$ (110 pixels instead of 95 at full resolution).
`renderBorder` also sets the region of interest in
[`getRegionsOfInterest`](DenoiseSharpen.cpp#L3184-L3254), so the two always agree. With an Adaptive
Radius of 0 the threshold depends on the whole image, so the plug-in then asks for the whole source
and does not support tiles.

## 1. Colour model conversion

Noise is rarely spread evenly over R, G and B: in most cameras it is mainly in the chroma, and the
eye is less sensitive to it there. Removing it in a colour model that separates luminance from
chroma lets the plug-in smooth the chroma hard while keeping the luminance details. That is why
the conversion comes first.

Each source pixel is first unpremultiplied if (Un)premult is checked (by the alpha, or by
$1 - \alpha$ with the Invert next to it; **Alpha** under Edge cases gives its edges). Its colour is
then converted in place by
[`toColorModel`](DenoiseSharpen.cpp#L1341-L1370):

- **Y'CbCr** (the default): the Rec. 709 transfer function, then the Rec. 709 Y'PbPr matrix.
- **L\*a\*b\***: CIE L\*a\*b\* from linear Rec. 709 RGB.
- **R'G'B'**: the Rec. 709 transfer function alone.
- **Linear RGB**: unchanged.

Float and 16-bit images are taken as linear. Byte images are taken as already gamma-encoded: they
skip the transfer function in Y'CbCr and R'G'B', and they are linearized before L\*a\*b\*.

In R'G'B' and linear RGB, each channel is processed on its own and an unchecked channel is not
processed at all. In Y'CbCr and L\*a\*b\*, a channel mixes R, G and B, so the three colour
channels are processed together as soon as any of R, G or B is checked. The unchecked ones are then
restored from the source at the output stage
([`isRGBColorModel`](DenoiseSharpen.cpp#L1333-L1339),
[`selectProcessedChannels`](DenoiseSharpen.cpp#L2738-L2758)). A channel is also skipped when its
parameters cannot change it, that is, when no frequency band has both a positive noise level and a
positive denoise amount and there is no sharpening.

## 2. Wavelet decomposition

Once the channel is in its colour model, it is split into frequency bands. This decomposition
separates noise from picture: fine-grained noise ends up mostly in the finest levels, and large
structures in the coarse ones and in the residual. Every later stage works on its coefficients.

Let $c_0$ be the channel (an image of $W \times H$ pixels). The "a trous" (with holes) algorithm of
Holschneider et al. (1989) [[2]](#ref-2) computes the smoothed images $c_{\ell+1} = h_\ell * c_\ell$, where $h_\ell$ is a separable
low-pass filter whose taps are $2^\ell$ pixels apart, and the detail coefficients of level $\ell$,

```math
w_\ell = c_\ell - c_{\ell+1}, \qquad \ell = 0, \dots, L .
```

Nothing is decimated: every level has the size of the image, so the decomposition is translation
invariant and the channel is the exact sum of the details and the last smoothed image,

```math
c_0 = c_{L+1} + \sum_{\ell=0}^{L} w_\ell .
```

By default (B3 Spline Interpolation checked) the filter is the B3 spline
$h = (1, 4, 6, 4, 1)/16$; otherwise it is the linear filter $(1, 2, 1)/4$. Both are applied along
the rows, then along the columns, and mirror the image at its edges
([`hat_transform_linear`](DenoiseSharpen.cpp#L1421-L1447),
[`hat_transform_b3`](DenoiseSharpen.cpp#L1449-L1475)). The figure below shows the B3 filter of the
first three levels. The five taps stay the same, but they move apart at each level, and the holes
between them give the method its name.

![The B3 spline filter of levels 0, 1 and 2: five taps, 1, 2 and 4 pixels apart](doc/atrous.png)

Doubling the spacing at each level halves the band of frequencies of each detail image without
ever resampling the image. Level 0 holds the finest details (about 2 pixels), and level 4 the
details around 32 pixels.

Each level is computed in two passes ([`smoothRow`](DenoiseSharpen.cpp#L1517-L1533) and
[`smoothColumnAndExtractDetail`](DenoiseSharpen.cpp#L1535-L1560)). The row pass writes the smoothed
rows to a work image. The column pass smooths them along the columns and subtracts the result from
the current image, so that the current image becomes $w_\ell$ and the work image becomes
$c_{\ell+1}$. The column pass also returns the sum of the squares of $w_\ell$, which the global
threshold needs. Two work images alternate between levels, so a channel needs three images, plus
a fourth for the adaptive threshold.

The number of levels depends on the render scale and on the image size
([`lastWaveletLevel`](DenoiseSharpen.cpp#L1493-L1515)). At full resolution, there are five levels
(0 to 4). At a render scale of $2^{-s}$ (rounded down to a power of two by
[`startLevelFromRenderScale`](DenoiseSharpen.cpp#L1400-L1413)), level $\ell$ of the reduced image
holds the frequencies of level $j = \ell + s$ at full resolution, so only levels $j \le 4$ are
computed. A proxy render thus removes the same frequencies as the full one. Levels are also dropped
while the image is smaller than the filter of the coarsest level needs ($4 \cdot 2^\ell$ pixels
for the B3 filter, $2 \cdot 2^\ell$ for the linear one).

## 3. Noise model and thresholds

The decomposition gives coefficients that mix signal and noise. To tell them apart, the plug-in
needs to know how much noise each level contains, which is what the noise model predicts.

For each channel $c$ and frequency band $f$ (0 to 3: High, Medium, Low and Very Low), the noise
level $n_{c,f}$ is a standard deviation measured at full resolution (by the analysis, section 8, or
typed in). It is first scaled by the gains
([`fetchThresholdsAndAmounts`](DenoiseSharpen.cpp#L2695-L2736)):

```math
\sigma_{c,f} = g_c \, G \, g_f \, n_{c,f},
```

where $g_c$ is the channel gain (Y/L/R Gain and the others), $G$ the Noise Level Gain, and $g_f$
the gain of the band (0 if its Denoise High, Medium, Low or Very Low Frequencies checkbox is
unchecked). The denoise amount of the channel
is $a_c = A \cdot A_c$, the Denoise Amount times the channel amount; it is 0 with the Sharpen
output, which then shows the sharpening alone.

The bands are independent noises: the noise of band $f$ appears in level $f$ and in every coarser
level. A white Gaussian noise of unit standard deviation gives detail coefficients of standard
deviation $k_j$ at level $j$. These responses were measured by filtering a Gaussian noise, and are
stored in the tables [`noise` and `noise_b3`](DenoiseSharpen.cpp#L452-L473) (0.8908, 0.2007,
0.0855, 0.0412 and 0.0206 for the B3 levels 0 to 4). The noise variance of level $j$ is thus
([`noiseVarianceAtLevel`](DenoiseSharpen.cpp#L1562-L1586))

```math
\sigma_{n,j}^2 = \sum_{f=0}^{\min(j,3)} \left( \sigma_{c,f} \, k_j \right)^2 .
```

The coefficients $w$ of the level have the variance $\sigma_y^2$, the mean of their squares (their
mean is 0). If the signal and the noise are independent, the signal variance is
$\sigma_y^2 - \sigma_{n,j}^2$. The BayesShrink rule of Chang, Yu and Vetterli (2000) [[1]](#ref-1) sets the soft threshold to the noise variance over the signal standard deviation
([`bayesShrinkThreshold`](DenoiseSharpen.cpp#L1588-L1597)):

```math
T = \frac{\sigma_{n,j}^2}{\sqrt{\max\left(10^{-30},\; \sigma_y^2 - \sigma_{n,j}^2\right)}} .
```

A level that holds mostly signal gets a low threshold, and a level that holds only noise gets a
huge one, which removes it all. The $10^{-30}$ keeps the division finite there.

## 4. Shrinkage

Knowing the threshold, the plug-in can now shrink the coefficients. This is where the noise is
removed: coefficients smaller than the threshold are mostly noise, and the larger ones are mostly
signal plus a bit of noise.

Each coefficient $w$ is soft-thresholded, which moves it towards 0 by $T$ and sets it to 0 if it is
smaller. With the denoise amount $a$ of the channel, the shrinkage is only partial
([`shrinkAndAddDetail`](DenoiseSharpen.cpp#L1614-L1646)):

```math
\tilde w =
\begin{cases}
w - a\,T\,\mathrm{sgn}(w) & \text{if } |w| > T,
\\ (1 - a)\, w & \text{otherwise.}
\end{cases}
```

With $a = 1$ this is the usual soft threshold $S_T(w) = \mathrm{sgn}(w)\max(|w| - T, 0)$,
which section 5 also uses. The figure shows what one coefficient contributes to the result for
$T = 1$. The blue curve is the soft threshold, which flattens small coefficients and moves large
ones by $T$. The green curve is the partial shrinkage of a Denoise Amount of 0.5. The red curve
adds the sharpening of section 5.

![The contribution of one detail coefficient for T = 1: soft threshold, partial shrinkage, and soft threshold with sharpening](doc/shrink.png)

Where the signal variance $\sigma_y^2$ comes from decides between the two modes. With an Adaptive
Radius of 0, it is the mean of $w^2$ over the whole source window, one threshold per level
([`shrinkAndAddDetails`](DenoiseSharpen.cpp#L2328-L2348)). With an Adaptive Radius $`R \gt 0`$ (4 by
default), it is the mean of $w^2$ in a square window of radius $`(R + q)\,2^\ell`$ pixels around each
pixel, clipped to the image, so that each pixel gets its own threshold. The window grows with the
level, like the filter. The local means come from a summed-area table of $w^2$: one pass of prefix
sums along the rows ([`sumSquaresAlongRow`](DenoiseSharpen.cpp#L1648-L1666)), one along the columns
([`sumAlongColumn`](DenoiseSharpen.cpp#L1668-L1682)), then four lookups per pixel
([`localMeanSquare`](DenoiseSharpen.cpp#L1684-L1708),
[`shrinkAndAddDetailsAdaptiveRow`](DenoiseSharpen.cpp#L1710-L1729)). Near an edge or in a texture,
the local signal variance is high and the threshold low, so details are kept; in a flat area it is
close to the noise variance, and the threshold is high.

The summed-area table is in double precision. Its sums grow with the distance from the corner of
the source window, and a window sum is the difference of four of them, so far from that corner a
float table would lose the low bits of the window sums. Since the corner is that of the source
window, a tile and the full render would then round differently: with a float table, they differed
by up to about $10^{-3}$ on a noisy image of a few hundred pixels. In double, the rounding is about
$10^{-16}$ of the sums, far below the float precision of the threshold, and a tile matches the
full render.

## 5. Sharpening

The shrinkage has just split each level into what is kept as signal and what is dropped as noise.
Sharpening uses that split: amplifying only the kept part boosts details without boosting noise,
which is why it comes after the shrinkage and not before.

The sharpening weight of level $j$ (at full resolution) is a Gaussian of the level number centred on
a radius $r$ that Sharpen Size $z$ sets
([`sharpenWeight`](DenoiseSharpen.cpp#L1599-L1612), [`fetchThresholdsAndAmounts`](DenoiseSharpen.cpp#L2722-L2728)):

```math
\beta_j = A_s \exp\left( -\frac{(j - r)^2}{1.5} \right), \qquad r = \log_2 \max\left(10^{-30}, z\right) - 3,
```

where $A_s$ is the Sharpen Amount (0 by default, and 0 with the Noise output). A size of 8 centres
the boost on level 0, and each doubling of the size moves it one level coarser. The default size,
10, gives $r \approx 0.32$. The level then adds $`\beta_j\,S_T(w)`$ to the result: the strictly
soft-thresholded coefficient, whatever the denoise amount. The figure shows $\beta_j / A_s$ for
three sizes.

![The sharpen weight of each level for Sharpen Size 4, 10 and 32](doc/sharpen-weight.png)

Every computed level is sharpened, the finest one included (level 0 at full resolution, and the
level of the render scale in a proxy render), whose weight is the largest for the sizes below
about 11.

With Sharpen Y Only (the default) only the first channel (Y or L) is sharpened. In R'G'B' and
linear RGB, which have no luminance channel, the three colour channels are sharpened alike. With
Sharpen Y Only unchecked, every processed channel is sharpened, alpha included.

## 6. Reconstruction

The levels have now been shrunk and sharpened one by one. The reconstruction puts them back
together: since the decomposition is an exact sum, the denoised channel is the sum of what each
level keeps.

```math
\hat c_0 = c_{L+1} + \sum_{\ell=0}^{L} \left( \tilde w_\ell + \beta_{\ell+s}\, S_T(w_\ell) \right) ,
```

where $s$ is the exponent of the render scale $2^{-s}$ (section 2), so that $\beta$ is the weight of
the level at full resolution. The sum is accumulated in place as the loop runs. At level 0, the
channel image is the detail image $w_0$ itself, shrunk and sharpened in place. Each later level adds its contribution to that image, and at the end
the last smoothed image $c_{L+1}$ is added ([`addLowPass`](DenoiseSharpen.cpp#L2412-L2429)). With
every threshold at 0 and no sharpening, the sum gives back the channel exactly (up to the float
rounding). The figure shows the whole method on one row, with the same filter, five levels and
global thresholds: a noisy step and ramp, and its denoised version. The step stays sharp because
its coefficients are much larger than the thresholds, while the noise in the flat parts falls below
them.

![One row of a noisy step and ramp (sigma 0.05), denoised with five B3 levels and global thresholds](doc/denoise-1d.png)

Stages 2 to 6 run over whole images, so they are the parallel part of the render. With OpenMP each
one is a parallel loop; otherwise it is a multithread-suite processor. Both call the same per-row or
per-column function ([the stage loops](DenoiseSharpen.cpp#L2268-L2429), from `smoothRows` to
`addLowPass`), so the two builds compute the same values. The one sum over the whole image, that of
the squares of a level (the global threshold), keeps one partial sum per column and adds them in
column order afterwards, so it does not depend on the threads either, and a render gives the same
bits from run to run.

## 7. Output

The channels now hold the denoised picture in the colour model. The output stage brings it back to
the image and combines it with the source
([`writeOutput`](DenoiseSharpen.cpp#L2928-L3027)).

Each pixel of the render window is converted back from the colour model
([`fromColorModel`](DenoiseSharpen.cpp#L1372-L1398)), multiplied back by the input alpha if
(Un)premult is checked (by $1 - \alpha$ with its Invert; **Alpha** under Edge cases gives the
edges), then masked and mixed with the source: the
Mask input (inverted with the Mask's Invert, and only at the edge of the mask with Fringe) and Mix
blend the result with the source pixel. The channels that were not processed are copied from the
source, so an unchecked channel is unchanged even in Y'CbCr, where it was processed with the others.

The Output choice selects what is written:

- **Result** (the default): the denoised and sharpened image.
- **Noise**: the result minus the source, with no sharpening, which should show only noise.
- **Sharpen**: the result minus the source, with no denoising, which should show only details.

On an Alpha image, the only channel follows the A checkbox. A float image holds the plain
difference: 0 means no difference, and the unprocessed channels are 0. An 8-bit or 16-bit image
cannot hold a negative value, so the difference is taken first, between the masked and mixed result
before it is rounded to a sample (SupportExt's `ofxsMaskMixWeight`) and the source
sample, and only then offset by half the range, clamped and rounded to the sample range
([`offsetDifferenceSample`](DenoiseSharpen.cpp#L2907-L2926)). There, 0.5 (128 or 32768) means no
difference, also in the unprocessed channels, which have no difference, and a difference beyond
about $\pm 0.5$ is clipped instead of wrapping around.

## 8. Noise analysis

All the thresholds rest on the noise levels $n_{c,f}$. The analysis measures them on a region of
the image that should contain only noise, using the same decomposition
([`analyzeNoiseLevelsForBitDepth`](DenoiseSharpen.cpp#L3715-L3928),
[`sigma_mad`](DenoiseSharpen.cpp#L2534-L2589)).

The region is the rectangle of Bottom Left and Size, in canonical coordinates: the pixels, at render
scale 1, that are entirely inside it, at least 80 by 80 of them. It is read from the AnalysisSource
input if it is connected, else from Source, and it is converted to the colour model as in section 1.
If AnalysisMask is connected, only the pixels where the mask is not zero are analyzed, or only those
where it is zero if Invert AnalysisMask is checked. This checkbox is the AnalysisMask's own: the
Invert of the Mask input only applies to the render (section 7).

AnalysisSource and AnalysisMask keep their own depth, components and pixel aspect ratio
([`getClipPreferences`](DenoiseSharpen.cpp#L3119-L3182)): connecting them changes the noise levels that the
analysis measures, but never the output's format, which follows Source. The mask is read at the
canonical position of each analysed pixel. An RGB AnalysisSource has alpha 1, and an RGBA one gives
only its colour to an RGB Source. A channel that the analysed image lacks gives a noise level of 0:
an Alpha AnalysisSource gives no colour noise to an RGB or RGBA Source, and an RGB one gives no
alpha noise to an RGBA or Alpha Source.

Each channel is decomposed into levels 0 to 3 at full resolution. At each level the noise of the detail
coefficients is estimated by the median absolute deviation of Donoho and Johnstone (1994) [[3]](#ref-3)
([`absoluteDetailsMedian`](DenoiseSharpen.cpp#L1731-L1762), [`madSigma`](DenoiseSharpen.cpp#L1764-L1771)),

```math
\hat\sigma_\ell = \frac{\mathrm{median}\,|w_\ell|}{0.6745},
```

which is the standard deviation of a Gaussian noise, and is little affected by a few large
coefficients (an edge). Dividing by the response $k_\ell$ gives the standard deviation
$t_\ell = \hat\sigma_\ell / k_\ell$ of a white noise that would produce it. Since the bands are
independent, $t_\ell^2$ is the sum of the variances of the bands 0 to $\ell$. Each band thus adds

```math
n_\ell = \sqrt{t_\ell^2 - t_{\ell-1}^2}
```

where $t_{\ell-1}$ is the largest of $t_0, \dots, t_{\ell-1}$. It is 0 if $t_\ell$ is not larger,
and $n_0 = t_0$ ([`bandNoiseLevel`](DenoiseSharpen.cpp#L1794-L1817)). White noise gives
$n_0 = \sigma$ and $n_1 = n_2 = n_3 \approx 0$, while correlated noise (film grain, demosaicing,
compression) also has coarser bands.

The analysis then checks that the region suits the measurement. These checks only produce the
Analysis Warning and never change the noise levels:

- too few pixels in the AnalysisMask (fewer than 80 × 80);
- a colour channel with more than 2 % of its values clipped at its minimum (0 or below) or its
  maximum (1 or above) ([`clippedChannelsReport`](DenoiseSharpen.cpp#L3643-L3713)), since clipping
  hides noise;
- details or texture: at levels 1 to 3 of a processed channel, the 90 % quantile of $|w_\ell|$ is
  more than 3.5 times its median, where Gaussian noise gives 2.44
  ([`detailsAreNotGaussian`](DenoiseSharpen.cpp#L1773-L1792)). Level 0 is not checked, because
  quantized low noise gives high ratios there.

Analyzing sets the noise levels, stores the analysis frame, and checks Lock Analysis and Apply.
Until it is checked, the plug-in passes its source through unchanged.

## Edge cases

**Render scale.** The levels follow the full-resolution frequencies (section 2), so a proxy render
computes fewer levels. Below a render scale of 1/16 no level is left, and the plug-in passes its
source through. Noise levels are full-resolution values and need no scaling.

**Small images.** Levels are dropped until the coarsest filter fits the image (section 2). An image
smaller than 4 pixels (B3) or 2 pixels (linear) in either direction is left unchanged.

**Alpha.** Alpha is processed only if A is checked. It has its own noise levels and amount, and it
is always processed alone (it is not part of the colour model). An Alpha image goes through the
alpha path only. With (Un)premult checked, the colour is divided by the input alpha before the
conversion, only where that alpha is in $(0, 1)$, and multiplied back by the same alpha afterwards.
The alpha is then left unchanged, even if A is checked (A is greyed out, and the alpha noise
parameters are hidden): the colour is black where the alpha is 0 or less (-inf included), and
denoised as it is stored where the alpha is 1 or more (+inf and NaN included). To denoise the
alpha of a premultiplied image too, uncheck (Un)premult and put an Unpremult node before DenoiseSharpen
and a Premult node after it. Version 1 divides by any alpha above `FLT_EPSILON` and multiplies back by
the processed alpha.

**Byte and 16-bit images.** Byte images are taken as gamma-encoded (section 1). Neither the
shrinkage nor the sharpening clamps, so a float result may leave the input range, while byte and
16-bit results are clamped when they are converted back.

**NaN and infinite samples.** The render does not test for them: they spread through the filter to
the neighbouring pixels of every level. The analysis makes a non-finite AnalysisMask sample finite
(NaN is outside the mask).

**Extreme parameters.** A Sharpen Size of 0 gives a radius of about $-103$ and no sharpening. Noise
levels or gains of 0 disable their band. The amounts are limited to [0, 1], so the shrinkage never
moves a coefficient past zero.

**Tiles.** With an Adaptive Radius above 0 the plug-in renders tiles, and a tile is the same as
the region of the full render: the border covers the adaptive window, and the summed-area table is
in double (section 4). In theory, the table's rounding, which depends on the corner of the source
window, could still move a threshold to the neighbouring float in a rare pixel; the tile tests
have found none.

**The global threshold** (Adaptive Radius 0) uses the coefficients of the whole source window, which
includes the border around the render window. Hosts render this mode without tiles, so the window
is normally the whole image.

## Cost

For a channel of $N = W \times H$ pixels and $L + 1$ levels, the decomposition costs $O(N)$ per
level: 5 (B3) or 3 (linear) multiply-adds per pixel per pass, two passes. The adaptive threshold
adds two prefix-sum passes and four lookups per pixel per level, which is also $O(N)$ and
independent of the radius. A full-resolution render of an RGB image thus costs about
$3 \times 5 \times O(N)$ (with alpha, $4 \times 5$). Memory is the channels plus two work images of
$N$ floats each, and with an Adaptive Radius above 0 the summed-area table, $N$ doubles, on the
render window enlarged by the border (63 pixels on each side at
full resolution with the B3 filter and Adaptive Radius 0, 110 with a radius of 1, 191 with the
default radius 4). The
analysis needs no full sort: its medians and quantiles are partial sorts (`nth_element`), $O(N)$
per level.

## Porting to the GPU

The cost above is a few dozen passes over the whole image, each with little arithmetic per pixel,
which makes the render bound by memory traffic rather than by computation. That is the kind of work
a GPU does well, and a port of the render is possible and worth it; the noise analysis is not.

**What each stage becomes.** The colour model conversion (section 1) and the output (section 7)
are per-pixel operations: one thread per pixel, one pass each. The decomposition (section 2) is,
at each level, two separable passes with five (B3) or three (linear) taps, $2^\ell$ pixels apart:
each output pixel gathers its taps, so it maps to one thread per pixel, with a tile of the input
and its border in shared (threadgroup) memory, of $`q\,2^\ell`$ pixels on each side at level
$\ell$. The four channels are best processed together, as one RGBA float image, which makes every
read and write a single vector access. The shrinkage, the sharpening and the reconstruction
(sections 4 to 6) are again per pixel, and they can be fused into the column pass of their level,
which saves one read and one write of the detail image. Two steps are not per-pixel operations.
The global threshold needs the sum of the squares of the coefficients of a level, a reduction,
which a GPU computes as a tree (per-block partial sums, then a sum of the partial sums). The
adaptive threshold needs the summed-area table of the squares, two prefix sums (one along the
rows, one along the columns), which a GPU computes with a parallel scan; the four lookups per pixel
that follow are a plain gather. In all, a level reads and writes the image about ten times, plus
two more passes for the summed-area table, and the render keeps two work images of the size of
the source window on the device, plus the summed-area table with an Adaptive Radius, as the CPU code
does.

**The noise analysis** (section 8) stays on the CPU. Its medians and quantiles are selections,
which have no simple and efficient GPU form, it runs on a small region (at least 80 by 80 pixels),
and it runs from a button, outside the render action, where the host gives CPU images only.

**Precision and determinism.** The CPU code keeps its per-level scalars in double: the noise
variances, the thresholds of the global mode and the sharpen weights. They are computed once per
level, so the host code can keep them in double and pass them to the kernels as floats, as the CPU
code already does when it calls the per-pixel functions. Two sums are in double on the CPU: the sum
of the squares of a column in the global mode, and the summed-area table in the adaptive mode. On
the GPU they would be in float, because Metal has no double and double is slow on consumer CUDA and
OpenCL devices. A tree reduction in float loses far less than a sequential float sum, so the global
threshold changes only in its last bits. A summed-area table in float, on the other hand, loses the
low bits of its window sums far from the corner of the source window (section 4): its thresholds
would differ from the CPU's by up to about $10^{-3}$ on a large image, and a tile from the full
render. A box sum computed separably, which reads $`2(R + q)\,2^\ell + 1`$ coefficients per pixel
and per direction, would avoid that loss, at a higher cost for large radii. The threshold formula needs no change: its $10^{-30}$ floor is a normal float.
The render does not test for NaN or infinity (see the edge cases): they spread through the filter,
and a NaN coefficient fails both comparisons of the soft threshold. Fast-math compilation may
assume that there are no NaNs and change these comparisons, so the kernels must be built without
it: no `--use_fast_math` for CUDA, no `-cl-fast-relaxed-math` or `-cl-finite-math-only` for
OpenCL, and fast math turned off in the Metal compile options (it is on by default). No step needs
atomics, and a reduction with a fixed tree gives the same result on every run of the same device,
but not the same bits as the CPU.

**CUDA, Metal, OpenCL and OpenGL.** The plug-in needs no FFT and no library: its kernels are small
loops of float arithmetic, so one kernel source, written in the common subset of CUDA C++, OpenCL C
and the Metal Shading Language with a few macros for the qualifiers and the thread indices, is
realistic for the three buffer APIs. The filter taps fall on whole pixels, and the image is
mirrored at its edges without repeating the edge pixel ($c_{-1} = c_1$): the kernels must read the
pixels themselves, and not through hardware texture sampling, whose bilinear filtering would blend
neighbours and whose mirrored-repeat mode repeats the edge pixel ($c_{-1} = c_0$), which would
change the result. OpenGL is the least suited of the four. The per-pixel stages and the separable
passes map to fragment shaders, one pass per framebuffer, with `texelFetch` reads of float
textures; but the reduction then takes a chain of passes that each halve the image, and the
prefix sums a logarithmic number of passes per direction and per level (or the separable box sum
above). Compute shaders would make both easy, but they need OpenGL 4.3, and macOS stops at OpenGL
4.1. The recommendation is therefore a buffer API first: OpenCL covers Linux, Windows and macOS
with one source, then Metal for macOS, where OpenCL is deprecated, and CUDA from the same kernels.
OpenGL only if a host offers nothing else.

**OFX integration.** The OFX 1.5 GPU render properties of `ofxGPURender.h` are set on the plug-in
descriptor: `kOfxImageEffectPropCudaRenderSupported` (with `kOfxImageEffectPropCudaStreamSupported`),
`kOfxImageEffectPropMetalRenderSupported`, `kOfxImageEffectPropOpenCLRenderSupported` (buffers) and
`kOfxImageEffectPropOpenGLRenderSupported`. In a render action, `kOfxImageEffectPropCudaEnabled`,
`kOfxImageEffectPropMetalEnabled`, `kOfxImageEffectPropOpenCLEnabled` or
`kOfxImageEffectPropOpenGLEnabled` tells the plug-in that the images are on the device, and the
work goes to the host's `kOfxImageEffectPropCudaStream`, `kOfxImageEffectPropMetalCommandQueue` or
`kOfxImageEffectPropOpenCLCommandQueue`; OpenGL instead loads textures through the
`kOfxOpenGLRenderSuite`, and builds its shaders in `kOfxActionOpenGLContextAttached`. The CPU path
stays as it is: it is what a host without these properties runs, which includes every OFX 1.4 host,
and it is what the plug-in runs when the host does not enable a GPU API for a render. The work
images of the render are then allocated on the device, and the enlarged region of interest
(section 2) is unchanged. Natron 2.6 renders OFX plug-ins with all four APIs. The plug-in has no
OpenGL render today, so there is nothing to reuse.

**Effort and order.** The port is a large task: four colour models, two filters, two threshold
modes, the mask and mix, and the host code of each API. The first step is the decomposition and the
reconstruction with every threshold at 0, which must give back the image up to the float rounding
and so checks the passes and the borders. The global threshold, the shrinkage and the sharpening
come next, then the colour models and the output, and last the adaptive threshold with its prefix
sums. The analysis stays on the CPU.

## Known differences from the reference host

The compatibility tests have no case for this plug-in, so no difference from the reference host is
known or documented.

## References

<a id="ref-1"></a>[1] S. G. Chang, B. Yu and M. Vetterli, "Adaptive wavelet thresholding for image
denoising and compression", IEEE Transactions on Image Processing 9(9), pp. 1532-1546, 2000,
[doi:10.1109/83.862633](https://doi.org/10.1109/83.862633).

<a id="ref-2"></a>[2] M. Holschneider, R. Kronland-Martinet, J. Morlet and Ph. Tchamitchian, "A real-time
algorithm for signal analysis with the help of the wavelet transform", in J.-M. Combes,
A. Grossmann and Ph. Tchamitchian (eds.), Wavelets: Time-Frequency Methods and Phase Space,
Springer, pp. 286-297, 1989, [doi:10.1007/978-3-642-97177-8_28](https://doi.org/10.1007/978-3-642-97177-8_28).

<a id="ref-3"></a>[3] D. L. Donoho and I. M. Johnstone, "Ideal spatial adaptation by wavelet shrinkage",
Biometrika 81(3), pp. 425-455, 1994, [doi:10.1093/biomet/81.3.425](https://doi.org/10.1093/biomet/81.3.425).
