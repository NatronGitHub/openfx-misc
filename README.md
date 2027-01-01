OpenFX-Misc [![GPL2 License](http://img.shields.io/:license-gpl2-blue.svg?style=flat-square)](https://github.com/NatronGitHub/openfx-misc/blob/master/LICENSE) [![Open Hub](https://www.openhub.net/p/openfx-misc/widgets/project_thin_badge?format=gif&ref=Thin+badge)](https://www.openhub.net/p/openfx-misc?ref=Thin+badge) [![CI](https://github.com/NatronGitHub/openfx-misc/actions/workflows/ci.yml/badge.svg?branch=master)](https://github.com/NatronGitHub/openfx-misc/actions/workflows/ci.yml)
===========

Miscellaneous OFX / OpenFX / Open Effects plugins.

These plugins were primarily developped for
[Natron](http://natron.inria.fr), but may be used with other
[OpenFX](http://openeffects.org) hosts.

More information about OpenFX Hosts, OpenFX Plugins (commercial or
free), and OpenFX documentation can be found at
<http://devernay.free.fr/hacks/openfx/>.

Downloads
---------

### Source

To compile openfx-misc from source, see the Installation section below. There is no official source release: the openfx-misc source repository is composed of a stable set of plugins, and new plugins are introduced as beta features until they are considered stable.

### Binaries

The easiest way to get these plugins is to install
[Natron](https://natrongithub.github.io/): they are included in all Natron binary
distributions, so there is nothing else to install.

### Binary downloads

To use the plugins with another OpenFX host, download them from the
[GitHub releases](https://github.com/NatronGitHub/openfx-misc/releases) (built by
`.github/workflows/release.yml` from the release tags). There are five or six downloads for
each platform: `linux-x86_64` (built on Rocky Linux 9), `macos-universal` (macOS 14 or later),
and, built with Microsoft Visual C++, `windows-x86_64-msvc` (x64) and `windows-arm64x-msvc`
(Windows on Arm: Arm64X binaries in `Contents/Win-arm64ec`, for Arm64EC hosts, and ARM64 ones in
`Contents/Win-arm64`, for native ARM64 hosts; it has no `Contents/Win64`, so an x64 host emulated
on Windows on Arm that looks only there, as most x64 hosts do, needs `windows-x86_64-msvc`).
The x86-64 downloads, `linux-x86_64` and `windows-x86_64-msvc`, need a processor with SSE4.2
(x86-64-v2: see [how to check the processor](https://natron.readthedocs.io/en/rb-2.6/guide/getstarted-installation.html#checking-the-processor)).
The downloads of each platform:

- `openfx-misc-<version>-<platform>`: the full set, the same plugins as in Natron:
  `Misc.ofx.bundle`, `CImg.ofx.bundle` and `Shadertoy.ofx.bundle`. On Linux, macOS and Windows
  x64, Shadertoy is the OSMesa variant (it can also render on the CPU, when the host has no OpenGL
  rendering), linked with a prebuilt static OSMesa and LLVM from
  [osmesa-install](https://github.com/devernay/osmesa-install) (on Windows, its MSVC build, with
  the static runtime of the other bundles); on Windows on Arm, it is OpenGL only, since
  osmesa-install has no Arm64EC build, which the Arm64X binaries need.
- `openfx-misc-Shadertoy-OpenGL-<version>-<platform>`: `Shadertoy.ofx.bundle` alone,
  OpenGL only.
- `openfx-misc-Shadertoy-OSMesa-<version>-<platform>` (Linux, macOS and Windows x64):
  `Shadertoy.ofx.bundle` alone, OpenGL + OSMesa: the bundle of the full set. It is the only
  bundle with thread-local variables (in the static Mesa and LLVM that it links), and macOS
  never unloads such a binary: it stays loaded until the host quits, also when the host unloads
  its plugins (e.g. to rescan them). The OpenGL-only Shadertoy has none (on Linux and macOS,
  the unload test of the binary releases checks that this is the only binary with them; there
  is no unload test on Windows).
- `openfx-misc-DenoiseSharpen-<version>-<platform>`: `net.sf.openfx.DenoiseSharpen.ofx.bundle`, with
  only the DenoiseSharpen plugin. Older releases named it `DenoiseSharpen.ofx.bundle`: remove that
  old bundle from your plugins directory.
- `openfx-misc-NoOp-<version>-<platform>`: `net.sf.openfx.NoOpPlugin.ofx.bundle`, with only
  the NoOp plugin, whose "Host Info..." button shows what the OpenFX host supports (in the
  format of [README-hosts.txt](README-hosts.txt), also saved to `OFXHostInfo-<host>.txt` in
  the temporary directory), to paste into a bug report.
- `openfx-misc-symbols-<version>-<platform>` (`windows-x86_64-msvc` and `windows-arm64x-msvc`):
  the debug symbols (`.pdb` files) of every binary, to read a host's crash dumps; not needed to
  use the plugins.

The Linux bundles are built on Rocky Linux 9 (Natron 2.6's baseline), and need glibc 2.34
or later, the system's libstdc++ (GCC 11 or later), `libGL.so.1` (OpenGL) and `libgomp.so.1`
(GCC's OpenMP runtime, needed by `Misc.ofx` (DenoiseSharpen), `CImg.ofx` and the standalone
`net.sf.openfx.DenoiseSharpen.ofx`): these system libraries are never bundled. Any other library is
inside the bundle (`<bundle>.ofx.bundle/Libraries`).

**Shader cache of the OSMesa Shadertoy** (Linux and macOS): its CPU renderer (llvmpipe) can keep
the shaders that it compiles in an on-disk cache, which is off by default. With a warm cache, the
first render of a shader skips that compilation, which helps batch and render-farm renders, where
each process compiles again. To turn it on, set these environment variables before starting the
host: `MESA_SHADER_CACHE_DISABLE=false` and `MESA_SHADER_CACHE_DIR=<a directory>` (on a render
farm, a local directory on each machine). Always set the directory: otherwise Mesa uses the
user's shared `$XDG_CACHE_HOME/mesa_shader_cache_db` (by default `~/.cache/mesa_shader_cache_db`).
The variables also reach the host's own Mesa, if it uses one (Linux), and the processes that the
host starts. The cache is tied to the Shadertoy binary: a new version starts with an empty cache.
Its size is capped at 1 GB by default (`MESA_SHADER_CACHE_MAX_SIZE`).
Natron does not turn the cache on: set these variables in its environment.
The Windows OSMesa Shadertoy has no shader cache.

**Install either the full set or standalone bundles, not both**: the standalone
bundles contain the same plugins, with the same identifiers and versions, as the full
set (DenoiseSharpen and NoOp are also in `Misc.ofx.bundle`), and a host must not find a plugin
twice. Install only one Shadertoy: the Shadertoy downloads and the full set's
`Shadertoy.ofx.bundle` all have the same plugin identifier. Each archive has a `README.txt`
that tells where to install it, as for the [development builds](#development-builds) (unpack, copy the bundles, restart the
host). Its `LICENSE.txt` is openfx-misc's license
(GPLv2 or later), and `LICENSES/` has the licenses of the third-party code in the bundles
(openfx's Support library; freeglut's text renderer and pixman's blend modes, from SupportExt,
in Misc; CImg, with the CeCILL-C text, and pocketfft; and Mesa and LLVM in the OSMesa Shadertoy, which
also carries them in `Shadertoy.ofx.bundle/Contents/Resources/licenses`). Misc also contains
`Misc/randomGenerator.cpp` (MT19937, GNU Library GPL v2 or later) and the Yadif code of
`Deinterlace/Deinterlace.cpp` (from FFmpeg, LGPL 2.1 or later), distributed under the GPL as part of Misc.
The CUDA kernels in Misc and CImg contain compiled math functions of LLVM libc (Apache License 2.0
with LLVM Exceptions, `SupportExt/third_party/llvm-libc`), which these exceptions let a binary carry
without the license text. The GPU kernels are decompressed by puff, from zlib (Copyright (C)
2002-2013 Mark Adler, zlib license, `SupportExt/third_party/puff`). Distortion's PFBarrel (`.pfb`)
file reader contains code "Copyright (C) 2011 The Pixel Farm Ltd", distributed under the GPL as part
of Misc.
Each archive also has a `SOURCES.txt` (attached next to it as `<archive>.SOURCES.txt`), which says
where the complete corresponding source code of its bundles is, and `sources/`, the list of every
source: this repository's
[`natron-sources`](https://github.com/NatronGitHub/openfx-misc/releases/tag/natron-sources)
release (the files `openfx-misc-<commit>-*`: the commit with its submodules, and the list), with the
upstream files that the build downloads (CImg, pocketfft, and the Mesa, GLU and LLVM of the OSMesa
Shadertoy) on its `natron-sources-upstream-<N>` releases, and Natron's SourceForge mirror. The source
of a download stays there at least as long as the download does.

### Development builds

Binaries are also built by the continuous integration. They are not kept for every
change, only for pre-release
tags (tags that start with `Natron-` and contain `-rc`, `-beta` or `-alpha`, in any
case, such as `Natron-2.6.0-RC1` or `Natron-2.6.0-beta1`; not final releases such
as `Natron-2.5.0`) and for builds that a maintainer starts by hand:

1. Go to the
   [GitHub Actions page](https://github.com/NatronGitHub/openfx-misc/actions/workflows/ci.yml)
   and click on the latest successful run that has artifacts (a pre-release tag such
   as `Natron-2.6.0-RC1`, or a run started with "Run workflow").
2. At the bottom of the page, in the "Artifacts" section, download the archive for
   your system (you must be logged in to GitHub):
   - `openfx-misc-build-ubuntu_24-release`: Linux (64-bit) plugins, built on
     Ubuntu 24.04.
   - `openfx-misc-build-macos-release`: macOS plugins for Apple silicon (arm64),
     macOS 14 or later.
   - `openfx-misc-build-windows-release`: Windows (64-bit, MSYS2 UCRT64) plugins,
     Windows 10 or later (they use the Universal C Runtime), on a processor with SSE4.2.

   Weekly Windows builds (every Saturday, and on demand), made with MSVC, are also kept for
   30 days on the [weekly builds page](https://github.com/NatronGitHub/openfx-misc/actions/workflows/nightly.yml):
   `openfx-misc-nightly-windows-msvc-x64` (x64, SSE4.2) and `openfx-misc-nightly-windows-msvc-arm64x`
   (Windows on Arm: Arm64X binaries in `Contents/Win-arm64ec`, for Arm64EC hosts, and ARM64
   ones in `Contents/Win-arm64`, for native ARM64 hosts). Each holds the zip files of a
   release: the full set, Shadertoy (OpenGL only, and on x64 also OSMesa), DenoiseSharpen and
   NoOp alone. As in the releases, the x64 full set has the OSMesa Shadertoy, and the Windows on
   Arm one an OpenGL-only Shadertoy. The builds of master that passed their tests are also
   assets of the
   [`natron_testing`](https://github.com/NatronGitHub/openfx-misc/releases/tag/natron_testing)
   release, which needs no login: `openfx-misc-master-<platform>-<date>-<commit>.zip` (the full
   set), with `-Shadertoy-OpenGL.zip`, `-Shadertoy-OSMesa.zip` (x64), `-DenoiseSharpen.zip`,
   `-NoOp.zip`, `-symbols.zip` (the debug symbols), `-tests.txt` (the test results) and
   `.SOURCES.txt` (where the source code of the build is, as in the releases), for
   `windows-x86_64-msvc` and `windows-arm64x-msvc`; for `macos-arm64` (Apple silicon, macOS 14
   or later), the same as `.tar.gz` files, with the OSMesa Shadertoy (also in the full set) and
   the debug symbols as dSYM bundles. They are deleted after 30 days, but the two latest builds
   of each platform are always kept.

   Artifacts are deleted by GitHub after 90 days. If there is none, you can
   [compile the plugins](#using-cmake) yourself (CMake's
   `-DOFX_PLUGIN_BUNDLES=SEPARATE` builds one bundle per plugin, if you only need a few
   of them).
3. Unzip the archive. It contains directories named `*.ofx.bundle` (for example
   `Misc.ofx.bundle`, `CImg.ofx.bundle`, `Shadertoy.ofx.bundle`).
4. Copy these `*.ofx.bundle` directories into the standard OpenFX plugins
   directory for your system (create it if it does not exist). Copy each whole
   directory without renaming it: the host needs the complete bundle, not only the
   `.ofx` file inside it.
   - Linux: `/usr/OFX/Plugins`
   - macOS: `/Library/OFX/Plugins`
   - Windows: `C:\Program Files\Common Files\OFX\Plugins`
5. On macOS, the downloaded plugins are not signed, and macOS may refuse to load
   them. To allow them, run in a Terminal, for each bundle:
   `sudo xattr -dr com.apple.quarantine /Library/OFX/Plugins/Misc.ofx.bundle`
6. Restart your OpenFX host.

### Natron's testing bundles

[Natron](https://github.com/NatronGitHub/Natron)'s CI can test Natron with the openfx-misc
plug-ins of the assets of the
[`natron_testing`](https://github.com/NatronGitHub/openfx-misc/releases/tag/natron_testing)
release (a prerelease, as openfx-io's
[`natron_testing`](https://github.com/NatronGitHub/openfx-io/releases/tag/natron_testing)):

| Asset | Natron's CI downloads it | Built by (workflow, job), artifact |
|-------|--------------------------|------------------------------------|
| `openfx-misc-build-windows_ucrt64-testing.zip` | yes: Windows, MSYS2 UCRT64 | ci.yml, `build_windows` (MSYS2 UCRT64), `openfx-misc-build-windows_ucrt64-testing` |
| `openfx-misc-build-rocky9-testing.zip` | yes: Linux | ci.yml, `build_linux_rocky9` (Rocky Linux 9, as the binary release), `openfx-misc-build-rocky9-testing` |
| `openfx-misc-build-windows_msvc_x64-testing.zip` | not yet | nightly.yml (weekly), `windows_msvc` (MSVC x64), `openfx-misc-build-windows_msvc_x64-testing` |
| `openfx-misc-build-windows_msvc_arm64x-testing.zip` | no (Windows on Arm) | nightly.yml (weekly), `windows_msvc` and `windows_msvc_arm` (MSVC Arm64X), `openfx-misc-build-windows_msvc_arm64x-testing` |
| `openfx-misc-build-macos_arm64-testing.zip` | not yet: macOS, Apple silicon | nightly.yml (weekly), `macos` (its release build, macOS 14.0), `openfx-misc-build-macos_arm64-testing` |

Natron unzips each asset into its plug-in directory (next to openfx-io's `IO.ofx.bundle`): the
zip holds `Misc.ofx.bundle`, `CImg.ofx.bundle` and `Shadertoy.ofx.bundle` at its root, and
`openfx-misc-testing/`, with a `README.txt` that gives the commit and the CI run, the
licenses, and `SOURCES.txt` and `sources/` (as in the binary downloads; the release also has each
zip's `SOURCES.txt` as `<asset>.SOURCES.txt`). They are not releases. In the Linux, UCRT64 and MSVC x64
bundles, Shadertoy is the OSMesa one of the binary downloads: it renders on the CPU when the host
does not render it with OpenGL, as in Natron's headless tests, and the same CI job load-tests and
render-tests it (and, on Linux, unload-tests it); it is built against the prebuilt OSMesa and LLVM of
[osmesa-install](https://github.com/devernay/osmesa-install), whose checksums are pinned in
[osmesa-install.sha256](.github/parameters/osmesa-install.sha256). In the MSVC Arm64X and macOS
bundles, Shadertoy is OpenGL only: it can't render in headless tests, and is there for load
tests. The Linux bundles are built as
the binary release (Rocky Linux 9 with gcc-toolset-14): they need the system's glibc 2.34 or
later, libstdc++, libGL and libgomp, and bundle none. The UCRT64 ones link the MinGW runtime
statically, and the MSVC ones the MSVC runtime; neither Windows build uses OpenMP. The macOS
bundles are for Apple silicon (arm64), load on macOS 14 or later, use no OpenMP and need only
the system's libraries.

The bundles are the ones that CI has just tested: on pushes to master (and manual runs of
[ci.yml](.github/workflows/ci.yml) on master), the Rocky Linux 9 and UCRT64 jobs upload them as
artifacts (kept 7 days), and so do the MSVC jobs and the macOS release build of the weekly
[nightly.yml](.github/workflows/nightly.yml) (scheduled and manual runs on master), after their
tests; [natron-testing.yml](.github/workflows/natron-testing.yml) then replaces the assets
with them when the run completes. Publishing waits for the whole run (ci.yml: about 25 minutes
after the push, macOS and the Arm64X build included). A job that failed uploads nothing, and its
asset stays as it was, so the assets may come from different commits. A run cancelled by a newer
push to master publishes nothing, and the newer run publishes when it completes. Each asset is
uploaded under a temporary name, then the old one is deleted and the new one renamed: an asset
is missing for one API call (delete, then rename), not for the whole upload. Pull requests, other branches and tags never publish anything. To publish again by hand (e.g.
after a failed run), run ci.yml or nightly.yml on master: natron-testing.yml publishes its bundles
when it completes. natron-testing.yml can also be run by hand, on master, to publish the latest
ci.yml and nightly.yml runs of master that still have their testing artifacts, or a given run:

```sh
gh workflow run ci.yml -R NatronGitHub/openfx-misc --ref master   # also builds macOS and the release artifacts
gh workflow run nightly.yml -R NatronGitHub/openfx-misc --ref master -f only=windows-msvc   # the MSVC ones
gh workflow run natron-testing.yml -R NatronGitHub/openfx-misc --ref master [-f run_id=<ci.yml or nightly.yml run>]
```

Don't dispatch nightly.yml while a weekly run is running or queued (the scheduled one starts on
Saturdays at 03:17 UTC): a new run on master waits for the one in progress, and it replaces a run
that is already waiting.

License
-------

<!-- BEGIN LICENSE BLOCK -->
Copyright (C) 2018-2020 The Natron Developers

Copyright (C) 2013-2018 INRIA

openfx-misc is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

openfx-misc is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with openfx-misc.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
<!-- END LICENSE BLOCK -->

Third-party code: the CImg plugins use [CImg](https://github.com/GreycLab/CImg)
(CeCILL-C or CeCILL), downloaded at build time (see below), and, for their Fourier transforms
(ConvolveCImg, DefocusCImg, ZDefocusCImg), [pocketfft](https://github.com/mreineck/pocketfft)
(BSD-3-Clause, header-only, downloaded at build time; the default), or optionally
[FFTW](https://www.fftw.org) (GPL, opt-in). Builds with pocketfft include its licence,
`Licence_pocketfft.txt`, in `CImg.ofx.bundle/Contents/Resources`. MatchGrade's alignment also
uses pocketfft, and `Misc.ofx.bundle/Contents/Resources` has the same licence file.

Contents
--------

Below is a short description of each plugin. The title of each section
is the plugin grouping (the OpenFX host may classify plugins by
grouping).

### Image

* CheckerBoardOFX: Generate an image with a checkerboard
* ColorBarsOFX: Generate an image with SMPTE color bars
* ColorWheelOFX: Generate an image with a color wheel
* ConstantOFX: Generate an image with a uniform color
* SolidOFX: Generate an image with a uniform opaque color

### Draw

* DiscBladesOFX: Generate a lens aperture shape (disc, or polygon with curved blades), to be used e.g. as the Filter input of ConvolveCImg.
* DitherOFX: Add uniform random noise to hide the banding of quantized images.
* FlareOFX: Add a lens flare element (a ring, a disc or a polygon) to the image.
* GlintOFX: Star-shaped rays from the bright parts of an image.
* GrainOFX: Add synthetic film grain, with presets of film stocks.
* NoiseCImg: Generate different kinds of noise.
* NoiseOFX: Generate a fractal gradient noise (fBm or turbulence), with a 2D transform and a 3D rotation of the noise.
* PlasmaCImg: Generate plasma noise.
* RadialOFX: Radial ramp.
* RampOFX: Draw a ramp between 2 edges.
* Rand: Generate a random field of noise.
* RectangleOFX: Draw a rectangle.
* RotoOFX: Create masks and shapes. Requires a host with mask editing
  capabilities (such as Natron).
* SectorStar: Generate a sector star test chart (sinusoidal or binary), also known as a Siemens star, star chart, star target or spoke target, each pixel the exact mean of the chart over its area, through any 2D transform.
* SparklesOFX: Draw rays, sparkles or fireworks from a point.
  

### Time

* AppendClipOFX: Put one clip after another.
* Deinterlace: Deinterlace input stream.
* FrameBlendOFX: Blend frames.
* FrameHoldOFX: Hold a frame, or subsample the input frames.
* FrameRangeOFX: Change the frame range of a clip. Useful with AppendClip
* NoTimeBlurOFX: Round fractional frames to integer values.
* RetimeOFX: Play the input clip at another speed.
* SlitScan: Per-pixel retiming.
* TimeBlurOFX: Average frames over a fractional shutter period.
* TimeBufferRead/TimeBufferWrite: Read from a buffer written during a previous render.
* TimeOffsetOFX: Shift the input clip by a number of frames, or play it backwards.

### Channel

* CopyOFX: Copy channels from A into B, with a mask and a mix (any layer on hosts with multiple layers).
* LayerRenameOFX: Rename the layers of the input with find and replace (on hosts that support multiple planes, e.g. Natron).
* ShuffleOFX: Rearrange channels from one or two inputs, and convert to a different bit depth (on hosts that support it).

### Color

* ClampOFX: Clamp values to a given interval.
* CMSTestPatternOFX: Generate the colors of a 3D LUT cube, for GenerateLUT to bake the color corrections applied to it.
* ColorCorrectOFX: Adjusts the saturation, contrast, gamma, gain and offset of an image.
* ColorLookupOFX: Apply a parametric lookup curve to each channel separately. 
* ColorSuppress: Remove a color/tint, or create a mask from that color.
* ColorTransferOFX: Match the colors of B to those of A, through the mean and standard deviation of each channel.
* CrosstalkOFX: Add or remove the bleeding of each color channel into the others, with a curve per channel pair.
* EqualizeCImg: Equalize the histogram.
* ExposureOFX: Adjust the exposure in stops, printer lights, film densities or Cineon code values.
* FillOFX: Replace the selected channels with a constant color, with a mask and a mix.
* GenerateLUTOFX: Write a 3D LUT file (.csp or .cube) of the color corrections applied to a CMSTestPattern.
* GradeOFX: Modify the tonal spread of an image from the white and black points.
* HistEqCImg: Equalize the luminance histogram. 
* HistogramOFX: Adjust the tonal range with input and output ranges and a gamma.
* HSVToolOFX: Adjust hue, saturation and brightness, or perform color replacement.
* HueCorrectOFX: Apply hue-dependent color adjustments using lookup curves.
* HueShiftOFX: Shift the hue and change the saturation in CIE XYZ space, with a single 3x3 matrix.
* InvertOFX: Invert the selected channels.
* Log2LinOFX: Convert between the Cineon log encoding and linear
* MatchGrade: Match the colours of one clip to another with a 3D LUT or a CDL, from a graded version of the same shot or from a different clip.
* Math/AddOFX: Add a constant to the selected channels.
* Math/ClipTestOFX: Draw zebra stripes on all pixels outside of the specified range.
* Math/ColorMatrixOFX: Multiply the RGBA channels by an arbitrary 4x4 matrix.
* Math/GammaOFX: Apply gamma function to the selected channels.
* Math/MultiplyOFX: Multiply the selected channels by a constant.
* MinColorOFX: Offset the selected channels so that the darkest value of the image becomes a target value.
* PLogLinOFX: Convert between linear and log representations using the Josh Pines log conversion.
* Quantize: Reduce the number of color levels with posterization or dithering.
* RolloffContrastOFX: Change the contrast around a center value, with soft shoulders that roll off towards black and white.
* SamplerOFX: Sample the values of a scan line as curves, drawn over the image in the viewer.
* SaturationOFX: Modify the color saturation of an image.
* SoftClipOFX: Compress bright colors smoothly under 1 instead of clipping them, optionally preserving their hue.
* Threshold: Threshold the selected channels to bring them within the 0-1 range.
* ToeOFX: Lift the black level with a rolloff that leaves the whites unchanged.
* Transform/RGB709ToLab and LabToRGB709: Convert to/from Lab color representation.
* Transform/RGB709ToXYZ and XYZToRGB709: Convert to/from XYZ color representation.
* Transform/RGBToHSI and HSIToRGB: Convert to/from HSI color representation. 
* Transform/RGBToHSL and HSLToRGB: Convert to/from HSL color representation. 
* Transform/RGBToHSV and HSVToRGB: Convert to/from HSV color representation.
* Transform/RGBToYCbCr601, YCbCrToRGB601, RGBToYCbCr709 and YCbCrToRGB709: Convert to/from YCbCr color representation. 
* Transform/RGBToYIQ, YIQToRGB, RGBToYDbDr and YDbDrToRGB: Convert to/from YIQ (NTSC) and YDbDr (SECAM) color representations.
* Transform/RGBToYPbPr601, YPbPrToRGB601, RGBToYPbPr709 and YPbPrToRGB709: Convert to/from YPbPr color representation. 
* Transform/RGBToYUV601, YUVToRGB601, RGBToYUV709 and YUVToRGB709: Convert to/from YUV color representation. 
* VectorToColor: Convert x and y vector components to a color representation.
* WhiteBalanceOFX: Correct the white balance by a chromatic adaptation (Bradford, CAT02...) from a source white (color temperature and tint, or a picked neutral color) to a target white, in linear RGB.

### Filter

* BlurCImg: Blur input stream by a quasi-Gaussian or Gaussian filter (recursive implementation), or compute derivatives.
* ChromaBlurCImg: Blur the chrominance components (usually to prep strongly compressed and chroma subsampled footage for keying).
* ConvolveCImg: Convolve the input by an arbitrary kernel image (e.g. an aperture shape, for bokeh effects), using the FFT.
* DefocusCImg: Lens blur (defocus) of the whole image, with an antialiased disc, Gaussian, bladed (polygonal iris) or custom (bokeh kernel from the Filter input, e.g. made with DiscBlades) aperture.
* DenoiseSharpen: Denoise and/or sharpen images using wavelet-based algorithms.
* DilateCImg/ErodeCImg: Dilate/erode input stream by a rectangular structuring element of specified size and Neumann (a.k.a. nearest) boundary conditions.
* DirBlurBareOFX (the inner step of DirBlurOFX, not meant for direct use; the hosts that support the obsolete flag hide it; see DirBlurOFX): the blur of DirBlurOFX with Quality dividing Length and Center at full resolution.
* DirBlurOFX: Directional, zoom or radial blur: the mean of point samples of the image along a line, towards a centre or around it (version 2; the obsolete version 1, DirBlur (Transform)OFX, is the mean of transformed copies of the image).
* Distance: Compute the distance from each pixel to the closest zero-valued pixel.
* EdgeDetectCImg: Perform edge detection by computing the image gradient magnitude.
* EdgeDetectWrapperCImg: Edge detection between a blur and an erosion: the blur of BlurCImg, the edges of EdgeDetectCImg and their threshold, then the erosion or dilation of ErodeBlurCImg.
* EdgeExtend: Fill a matte (i.e. a non-opaque color image with an alpha channel) by extending the edges of the matte.
* ErodeBlurCImg: Erode or dilate a mask by smoothing.
* ErodeSmoothCImg (obsolete, kept for existing projects; see FilterErodeCImg): Erode or dilate input stream using a [normalized power-weighted filter](http://dx.doi.org/10.1109/ICPR.2004.1334273).
* FilterErodeCImg: Erode or dilate by a weighted structuring element (box, triangle, quadratic or Gaussian), with fractional sizes.
* G'MIC Expression: Quickly generate or process image from mathematical formula evaluated for each pixel.
* GodRays: Average an image over a range of transforms, or create crepuscular rays.
* InpaintCImg: Inpaint the areas indicated by the Mask input using patch-based inpainting.
* Matrix3x3 and Matrix5x5: Apply a filter given by a 3x3 or 5x5 matrix.
* MedianCImg: Apply a [median filter](https://en.wikipedia.org/wiki/Median_filter) to input images.
* Shadertoy: Apply a [Shadertoy](http://www.shadertoy.com) fragment shader, with its Common and Buffer tabs (the buffers that read the image of the previous frame are not supported).
* SharpenCImg: Sharpen the input stream by enhancing its Laplacian.
* SharpenInvDiffCImg: Sharpen selected images by inverse diffusion.
* SharpenShockCImg: Sharpen selected images by shock filters.
* SmoothAnisotropicCImg: Smooth/Denoise input stream using anisotropic PDE-based smoothing.
* SmoothBilateralCImg: Blur input stream by bilateral filtering.
* SmoothBilateralGuidedCImg: Apply joint/cross bilateral filtering on image A, guided by the intensity differences of image B.
* SmoothGuidedCImg: Blur image, with the [Guided Image filter](http://research.microsoft.com/en-us/um/people/kahe/publications/pami12guidedfilter.pdf).
* SmoothPatchBasedCImg: Denoise selected images by non-local patch averaging.
* SmoothRollingGuidanceCImg: Filter out details under a given scale using the [Rolling Guidance filter](http://www.cse.cuhk.edu.hk/~leojia/projects/rollguidance/).
* SoftenCImg: Soften the input stream by reducing its Laplacian.
* VectorBlurOFX: Blur each pixel along its motion vector, to give motion blur to a picture rendered without it.
* ZDefocusCImg: Depth-dependent defocus (depth of field), using a depth or disparity map, with Gaussian, antialiased disc, or custom (bokeh kernel from the Filter input, e.g. made with DiscBlades) aperture.

### Keyer

* ChromaKeyerOFX: Apply chroma keying, as described in "Video Demystified" by Keith Jack.  
* Despill: Remove the unwanted color contamination of the foreground (spill) caused by the reflected color of the bluescreen/greenscreen, as described in "Digital Compositing for Film and Video" by Steve Wright.
* DifferenceOFX: Produce a rough matte from the difference of two images.
* HueKeyerOFX: Compute a key depending on hue value.
* KeyerOFX: A collection of simple keyers. 
* MatteMonitor: A Matte Monitor, as described in "Digital Compositing for Film and Video" by Steve Wright.
* PIK: A per-pixel color difference keyer that uses a mix operation instead of a max operation to combine the non-backing screen channels.
* ScreenKeyer: A colour-difference keyer that keys against one screen colour, with an intrinsic despill.
* note that HSVToolOFX (in the "Color" section) can also be used as a keyer.

### Merge

* AddMixOFX: Add A and B, each weighted by a curve of the alpha of A.
* ContactSheetOFX: Make a contact sheet from several inputs or frames.
* CopyRectangleOFX: Output B with a rectangle of A pasted into it.
* DissolveOFX: Weighted average of two inputs.
* KeyMixOFX: Mix A into B through a mask.
* LayerContactSheetOFX: Make a contact sheet from layers.
* MergeOFX: Combine two or more inputs pixel by pixel, with one of many operators.
* PreMultOFX/UnpremultOFX: Multiply/divide the selected channels by alpha (or another channel).
* SwitchOFX: Output one of the inputs, chosen by number.
* TimeDissolve: Dissolve from input A to input B over time.

### Transform

* AdjustRoD: Enlarges the input image by a given amount, with copies of the closest edge pixel (default) or black and transparent pixels.
* Card3DOFX: Transform an image as if it were projected on a 3D card.
* CornerPinOFX and CornerPinMaskedOFX: Move up to four points of an image to new positions (translation, rotation, scale, shear or perspective)
* CropOFX: Remove everything outside a rectangle of the image.
* GridWarpOFX: Warp an image with a pair of Bézier grids, from a source grid to a destination grid, and morph between two images ([tutorial](Distortion/GridWarp-tutorial.md)).
* IDistortOFX: Distort an image, based on a displacement map.
* LensDistortionOFX: Apply nonlinear lens distortion ([tutorial](Distortion/LensDistortion-tutorial.md)).
* MirrorOFX: Flip or flop the image.
* PositionOFX: Move an image by a whole number of pixels.
* Reformat: Convert image to a different image format and size.
* SpriteSheet: Use an image as a sprite sheet.
* STMapOFX: Move pixels around an image, based on a UVmap.
* TrackerPM: Point tracker based on pattern matching using an exhaustive search within an image region.
* TransformOFX and TransformMaskedOFX: Translate / Rotate / Scale a 2D image.

### Views

These plugins are compatible with the Sony Vegas and Nuke [multiview extensions](http://openeffects.org/standard_changes/multi-view-effects).

* JoinViewsOFX: Join two inputs into a multiview output: the Left input gives the first view, the Right input every other view.
* OneViewOFX: Output a single view of a multi-view input.
* Stereo/AnaglyphOFX: Combine two views of the input into one anaglyph image, by default the first two.
* Stereo/MixViewsOFX: Mix two views together: by default the first two views.
* Stereo/ReConvergeOFX: Shift the views horizontally so that a chosen point sits on the screen plane, using a disparity input.
* Stereo/SideBySideOFX: Place two views of the input side by side, by default the first two.

### Other

* ImageStatisticsOFX: Compute statistics over an image or a rectangular area, over a frame or a frame range, and the auto crop box: the bounding box of the pixels that are not black (by default), not zero, not transparent, or above a luminance threshold.
* NoOpOFX: Copies the input to the output. Useful for inspecting the properties of input and output clips, and (Host Info button) what the host supports.
* TestGarbageOutsideRenderWindowOFX: A buggy plugin that writes magenta outside its renderWindow. Magenta in the result is a host bug (Test bundle, debug builds only).
* TestIdentityLeftHalfOFX: Test the renderWindow passed to isIdentity. The right half must always be inverted, even after zooming on the left half and panning right (Test bundle).
* TestInfiniteRoDOFX: Returns an infinite region of definition. The checkerboard around the input must be clipped by the host, typically to the project extent (Test bundle).
* TestInfiniteRoIOFX: Asks for an infinite region of interest. The host must not hang, run out of memory or crash (Test bundle).
* TestRenderOFX: Test some rendering features of the OFX host: tiles, multiresolution and render scale (Test bundle, debug builds only).

Notes & Caveats
---------------

### What does the Roto plugin do?

If you use the Roto plugin in any other host than [Natron](http://natron.inria.fr), you will notice that it doesn't do much. Its role is just to provide an entry point for a host-based rotoscoping tool, which provides a roto mask to this plugin.

### GPU renders

The latest versions of these plugins also render on the GPU, in hosts that support the GPU renders
of OFX 1.5: BlurCImg, LaplacianCImg, SharpenCImg, SoftenCImg, ErodeBlurCImg, ErodeCImg, DilateCImg,
Transform, TransformMasked, CornerPin, CornerPinMasked, Card3D, Reformat and GodRays. They use Metal
on macOS, and OpenCL or CUDA on Linux and Windows; the host chooses. CUDA is in the binary
downloads for Linux and for Windows x64, not in those for Windows on Arm, and it is a build option
(`OFXMISC_GPU_CUDA`, see [Using CMake](#using-cmake)). It needs an NVIDIA driver of branch 525 or
later (CUDA 12.0), with a GPU of the Maxwell generation or later.
Where the parameters need the CPU, the plugin tells the host to render on the CPU; if a GPU render
fails, the host can render again on the CPU. The result is the same within rounding, except in a few
pixels of a motion blur, which may differ a little more (by up to about 0.001).

The first render of each kind (a filter, motion blur...) waits for the driver to compile its
kernels: about a second for a blur, 2 to 12 seconds for GodRays or a transform, and up to about half
a minute with the Feline downscale filter (measured on a Tesla T4). The driver keeps the result on
disk, so later sessions start at once, until the driver or the plugin is updated.

The environment variable `OFXS_GPU_DISABLE`, read when the host starts, turns GPU renders off: `1`
or `all` for every API, or a list such as `cuda` or `cuda,opencl`.

### The default parameters are too small on DaVinci Resolve

This is because Resolve does not support the `kOfxParamPropDefaultCoordinateSystem` property, and gives the plugin the normalised default as is (e.g. a size of 1x1 pixels instead of the project size). Two workarounds exist:

- SupportExt's `ofxsParamHelpers.h` (`ofxsSetDefaultCoordinateSystemNormalised()` in describe, `ofxsDenormaliseUntouchedDefault()` in the constructor), used by Card3D, CopyRectangle, Distortion, ImageStatistics, NoOp, Position, TrackerPM and ZDefocusCImg (Focus Point), and, through SupportExt's `ofxsTransformDenormaliseDefaults()`, by the Center of Transform, TransformMasked, DirBlur 1 and GodRays. New code should use it.
- the older secret boolean parameter (`kParamDefaultsNormalised`, look for the comment "Some hosts (e.g. Resolve) may not support normalized defaults"), used by CornerPin, DenoiseSharpen, HSVTool and SupportExt's ofxsGenerator (thus Crop, Rectangle, Radial and the other generators).

### ColorLookup does not work on Nuke 8 to 11, DaVinci Resolve...

Although Nuke 8 to 11 (11.1 is the last version known to be broken) claim via OpenFX that they support parametric parameters (i.e. adjustable parametric curves), these don't work (at least on OS X, and maybe on other platforms). A plugin that uses them appears in the plugin list, but cannot be instantiated. Nothing seems to happen, and the following message appears on the console (on OS X):

    Exception thrown
      basic_string::_S_construct NULL not valid

The same happens with other plugins using parametric parameters, such as TuttleHistogramKeyer.

openfx-misc therefore treats these versions as hosts without parametric parameters: ColorLookup and HueCorrect are not available in their contexts (describeInContext reports the parametric parameter suite as missing), and ColorCorrect, Retime and TimeDissolve work without their curves.

Parametric parameters work in older versions of Nuke (at least in Nuke 6 & 7).

DaVinci Resolve does not support parametric parameters.

Please [file an issue](https://github.com/NatronGitHub/openfx-misc/issues) if you think openfx-misc is doing something wrong, or you know of other hosts which have problems with parametric parameters.

Although ColorCorrect uses parametric parameters, it can still be instantiated on Nuke 8 to 11 and on DaVinci Resolve, but the curve ranges are not adjustable (shadows are decreasing linearly from 0 to 0.09, and highlights are increasing linearly from 0.5 to 1.0).


### Retime output does not contain motion blur, where is the "box" filter and the "shutter" parameter?

We should take the code from FrameBlend, simplify, and incorporate it in Retime.


Installation
------------

To install prebuilt binaries, see [Binaries](#binaries) above. This section
explains how to compile the plugins from source.

The plugins are compiled with CMake, on Linux, macOS, and Windows (MSYS2/MinGW-w64 or
Visual Studio). For an IDE, let CMake generate the project (see
[Xcode and Visual Studio](#xcode-and-visual-studio)). To contribute, see
[CONTRIBUTING.md](CONTRIBUTING.md).

The compiled `*.ofx.bundle` directories must end up in
the standard OpenFX plugins directory (listed in step 4 of [Binaries](#binaries)).

### Getting the sources from github

To fetch the latest sources from github, execute the following commands:

	git clone https://github.com/NatronGitHub/openfx-misc.git
	cd openfx-misc
	git submodule update --init --recursive

In order to get a specific tag, corresponding to a source release, do `git tag -l`
to get the list of tags, and then `git checkout tags/<tag_name>`
to checkout a given tag.

### Using CMake

CMake builds the bundles `Misc`, `CImg` and `Shadertoy`, plus `Test` and `DebugProxy` in
Debug builds. It needs CMake 3.21 or later (openfx's `cmake/OpenFX.cmake`). Only out-of-tree
builds are allowed. `CImg/CImg.h` and `CImg/Inpaint/inpaint.h` are downloaded and patched
(see [CImg.h and FFT](#cimgh-and-fft) below) at configure time if missing, at the version given in
`CImg/CImgVersion.mk`, and again when it or the patches change.
The bundles are assembled in `<build>/Plugins`, and `cmake --install` copies them into `<prefix>/OFX/Plugins` (openfx's `PLUGIN_INSTALLDIR`, relative to
`CMAKE_INSTALL_PREFIX`). For the OpenFX plugins directory, use the
prefix `/usr` on Linux and `/Library` on macOS. The builds use the Ninja generator
(`sudo port install ninja` on macOS, `ninja-build` with apt or dnf,
`pacman -S ${MINGW_PACKAGE_PREFIX}-ninja` in MSYS2; without Ninja, drop `-G Ninja`:
CMake's default generator works too):

	cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
	cmake --build build -j$(nproc)                # macOS: -j$(sysctl -n hw.ncpu)
	sudo cmake --install build --prefix /usr     # Linux: /usr/OFX/Plugins
	sudo cmake --install build --prefix /Library # macOS: /Library/OFX/Plugins

On Windows, use `--prefix "C:/Program Files/Common Files"`. This is a change from the
earlier CMake build, which installed the bundles at the root of `CMAKE_INSTALL_PREFIX`
(`/usr/local` by default); `-DPLUGIN_INSTALLDIR=<dir>` sets another directory, relative
to the prefix (or absolute). The main options are:

- `-DCMAKE_BUILD_TYPE=Release` (default; CMake's `-O3 -DNDEBUG`; for `-O2`, add
  `-DOFX_OPTFLAG=-O2` (openfx's option: the plugins and openfx::Support), or
  `-DCMAKE_CXX_FLAGS_RELEASE="-O2 -DNDEBUG"` (all targets)), `Debug` or
  `RelWithDebInfo`.
- `-DOFX_CXX_STANDARD=17` (default) or `20`.
- `-DOFX_USE_OPENMP=ON` (default): OpenMP in the CImg plugins and DenoiseSharpen, if
  found. With Apple clang, install libomp with MacPorts
  (`sudo port install libomp`), or give the prefix of another libomp with
  `-DOFX_LIBOMP_ROOT=<prefix>`. With MSYS2, install libgomp
  (`pacman -S ${MINGW_PACKAGE_PREFIX}-libgomp`); the bundles then need `libgomp-1.dll`
  even with `-static`, so the CI builds Windows without OpenMP. MSVC
  builds do not use OpenMP.
- `-DOFX_DEPLOY_BUNDLES=ON`: at install, copy the non-system libraries into the bundles
  (on macOS, `osxDeploy.sh`, which needs GNU sed (`sudo port install gsed`)). The bundles then also need these libraries' minimum
  macOS version (e.g. MacPorts' libomp is built for the build machine's macOS).
- `-DBUILD_CIMG_PLUGINS=OFF`, `-DBUILD_SHADERTOY=OFF`,
  `-DBUILD_MISC=OFF` (with `-DBUILD_CIMG_PLUGINS=OFF`: only `Shadertoy.ofx.bundle`).
- `-DOFX_PLUGIN_BUNDLES=SEPARATE` (openfx's option; default `COMBINED`): instead of
  `Misc`, `CImg` and `Shadertoy`, one bundle per plugin directory,
  named after its OFX identifier (e.g. `net.sf.openfx.Invert.ofx.bundle`,
  `net.sf.cimg.CImgBlur.ofx.bundle`), with that directory's icons only. Each is an
  install component named after the directory, with a `CImg` prefix for the CImg plugins
  (`cmake --install build --component Invert`, `--component CImgBlur`). The plugins are listed in `cmake/OFXMiscPlugins.cmake` (one line each). Install
  either set, never both: they have the same plugins.
- `-DOFXMISC_STANDALONE_BUNDLES="DenoiseSharpen;NoOp"`: with the combined bundles, also build
  these Misc plugins as their own bundle (`net.sf.openfx.DenoiseSharpen.ofx.bundle`,
  `net.sf.openfx.NoOpPlugin.ofx.bundle`), for the binary releases. They have the same plugins as `Misc.ofx.bundle`: install one or
  the other.
- `-DFFT=pocketfft|pow2|fftw3`: the FFT of the CImg plugins, see [CImg.h and FFT](#cimgh-and-fft) below
  (default `pocketfft`; `fftw3` is opt-in), and `-DOFX_LICENSE=GPL` (default) or
  `COMMERCIAL` (Natron's `NATRON_LICENSE`, as openfx-gmic's option), which refuses `fftw3`.
  With MSVC, the CImg.h patches need a POSIX `sh` in the `PATH` (e.g. Git for
  Windows'), or `-DCIMG_PATCH_SH=<path>`.
- `-DOFXMISC_GPU_CUDA=ON` (default OFF; Linux and Windows): the plugins that render on the GPU
  (see [GPU renders](#gpu-renders)) also render with CUDA. It needs a
  clang 18 or later with the NVPTX target, which only compiles the kernels of these plugins, into
  PTX; any compiler can build the rest. CMake takes the C++ compiler if it is such a clang, else the
  newest `clang++` on the `PATH`, or `-DSUPPORTEXT_CUDA_CLANG=<path of clang++>`, and stops if it
  finds none. The `clang` packages of Ubuntu 24.04, Rocky Linux 9 and MSYS2 have the target, as does
  LLVM's Windows installer, except version 19's. NVIDIA's CUDA Toolkit is not used. The kernels add
  about 2 MB to the bundles, and a few minutes of processor time to the build.
- `-DBUILD_TESTING=ON` and `-DBUILD_DEBUGPROXY=ON`: the Test and
  DebugProxy bundles. Their default is ON in Debug builds, at the first configure of a
  build directory: set them explicitly when changing `CMAKE_BUILD_TYPE` there.
- `-DBUILD_TEMPLATES=ON` (default OFF): the Templates bundle, the model plug-ins of
  `Templates/`, built to check that they still compile (not meant to be installed).
- MSVC: `-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded` links the C and C++ runtime
  statically (no Visual C++ redistributable needed), as the weekly builds
  (`.github/tools/msvc-build.sh`). Arm64X (one binary for Arm64EC and ARM64 hosts):
  an ARM64 build with `-DOFXMISC_ARM64X=ARM64 -DOFXMISC_ARM64X_DIR=<dir>`, then an
  Arm64EC build (`CFLAGS=-arm64EC CXXFLAGS=-arm64EC`) with `-DOFXMISC_ARM64X=ARM64EC` and the
  same `<dir>` (see `cmake/OFXMiscArm64X.cmake`, and `msvc-build.sh arm64x`).
- MinGW: `-DCMAKE_MODULE_LINKER_FLAGS=-static` links the MinGW runtime (libstdc++,
  libgcc, winpthread) statically, as the CI does, for hosts that do not ship it.
- `-DUSE_OSMESA=ON`: Shadertoy CPU rendering with a
  mangled OSMesa in `OSMESA_PATH` (default `/opt/osmesa`) and LLVM in `LLVM_PATH`
  (default `/opt/llvm`). With `-DOSMESA_PKGCONFIG_STATIC=ON` (as the binary releases),
  the static `libMangledOSMesa32.a` is linked with the flags of `pkg-config --static`
  (the `Libs.private` of `OSMESA_PATH`'s `osmesa.pc`); by default, those of
  `pkg-config --libs`. MSVC uses the CMake config of an osmesa-install MSVC archive
  (`find_package(OSMesa CONFIG)`, in `OSMESA_PATH`, the archive's `osmesa` directory, or
  `CMAKE_PREFIX_PATH`) instead: `windows-msvc-mt-x86_64` with
  `-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded` (as `msvc-build.sh --osmesa`), or
  `windows-msvc-md-x86_64` with `MultiThreadedDLL`; configure fails if the two runtimes differ.
  With osmesa-install r3 or later, see [Shader cache of the OSMesa Shadertoy](#binary-downloads)
  above.
- `-DOFX_BUILD_HOSTDEMO=ON`: also build openfx's test host `hostDemo` and install it into
  `<prefix>/bin`, for the render tests: `.github/tools/rendertest.sh <prefix>` (checks
  the outputs of a few plugins) and `.github/tools/smoketest.sh <prefix>` (renders every
  plugin with its default parameters); `tests/nuke` compares the plugins with a reference
  host (local only, see `tests/nuke/README.md`). hostDemo uses
  openfx's HostSupport library, which
  needs the system expat: `libexpat1-dev` (Debian, Ubuntu), `expat-devel` (Rocky, Fedora),
  MSYS2 `mingw-w64-ucrt-x86_64-expat`, vcpkg `expat`; on macOS, MacPorts' `expat`
  (`sudo port install expat`) or else the SDK's. The bundles, including DebugProxy, do not
  need expat.
- `-DOFXMISC_SUPPORTEXT_DIR=<dir>`: build with the openfx-supportext sources in `<dir>`
  instead of the `SupportExt` submodule (`smoketest.sh --supportext <dir> <prefix>`
  builds and tests that).

### CImg.h and FFT

The CImg plugins take `-DFFT=pocketfft|pow2|fftw3`, the library of the Fourier
transforms of ConvolveCImg, DefocusCImg, ZDefocusCImg and the `fft()` of ExpressionCImg:
- `pocketfft` (default): header-only, downloaded at a pinned commit, any image size.
  It has no dependency and no global state shared with other plugins, and it was faster
  than FFTW in our benchmarks. On Windows it is single-threaded (`POCKETFFT_NO_MULTITHREADING`,
  as in openfx-gmic): unloading the plugin deadlocked when its thread pool joined its
  threads under the loader lock. The thread pool of the pinned commit has no thread-local
  variable, so macOS can unload `CImg.ofx`.
  The header comes from SupportExt, at the commit pinned in `SupportExt/cmake/pocketfft.cmake`;
  each build directory downloads it once, and later configures work offline. An offline first
  configure takes `-DSUPPORTEXT_POCKETFFT=<path>`, a `pocketfft_hdronly.h` downloaded at that
  commit.
- `pow2`: CImg's own FFT, with no library and no download: an alternative (`-DFFT=pow2`) for a
  build that can neither download pocketfft nor be given its header. The images are padded to a
  power of two, which is slower and uses more memory.
- `fftw3`: FFTW, opt-in and GPL only. It needs FFTW >= 3.3.5, found with
  `pkg-config fftw3`, plus `fftw3_threads` (MacPorts' `fftw-3`, MSYS2's
  `${MINGW_PACKAGE_PREFIX}-fftw`, Ubuntu's `libfftw3-dev`). FFTW is a shared library
  with a single global planner that other plugins in the same host (e.g. openfx-gmic)
  also use, so the plugins make its planner thread-safe at load.

`CImg/CImg.h` (and `CImg/Inpaint/inpaint.h`) are downloaded by the CMake configure
at the version given in `CImg/CImgVersion.mk`, and checked against the `CIMG_SHA256` and
`INPAINT_SHA256` there (the configure fails on a mismatch). `inpaint.h` is then patched with
`CImg/Inpaint/inpaint.h.patch` (this needs `patch`), and `CImg.h` as openfx-gmic's: see
[CImg.h and openfx-gmic](CONTRIBUTING.md#cimgh-and-openfx-gmic) in CONTRIBUTING.md for the
patch policy and its weekly check. The patch scripts need a POSIX `sh`, `awk`, `head`, `tr`
and `wc`.

### Xcode and Visual Studio

CMake generates the IDE projects, with the same options as above. Set the install
prefix to the parent of the OpenFX plugins directory when generating. Xcode:

	cmake -S . -B build-xcode -G Xcode -DCMAKE_INSTALL_PREFIX=/Library
	open build-xcode/OpenFXMisc.xcodeproj

Visual Studio 2022 (x64; `-A ARM64` for ARM64, see the MSVC options above for Arm64X):

	cmake -S . -B build-vs -G "Visual Studio 17 2022" -A x64 -DCMAKE_INSTALL_PREFIX="C:/Program Files/Common Files"
	start build-vs\OpenFXMisc.sln

Build the `ALL_BUILD` target, then the install target (`install` in Xcode, `INSTALL`
in Visual Studio) to copy the bundles into `<prefix>/OFX/Plugins`; or, from a shell,
`cmake --build <build> --config Release` and `cmake --install <build> --config Release`.
Installing into `/Library` needs `sudo`, and into `C:/Program Files` an elevated prompt.

The IDE projects never build the debug-only bundles, even in their Debug configuration:
TimeBuffer and TestRender are only built with a single-configuration Debug
build (`-DCMAKE_BUILD_TYPE=Debug` with the Ninja or Unix Makefiles generator). Test and DebugProxy need
`-DBUILD_TESTING=ON -DBUILD_DEBUGPROXY=ON`.

Credits
-------

The stereoscopic plugins Anaglyph, JoinViews, MixViews, OneView,
ReConverge, SideBySide are by Frederic Devernay.

ColorLookup, Switch, TimeOffset, ChromaKeyer, Difference, Constant,
Shuffle, Rectangle, Radial, HSVTool, ImageStatistics, CheckerBoard,
Retime, SlitScan, ColorWheel, the color transform plugins and the
CImg plugins are by Frederic Devernay.

Merge, ColorCorrect, Grade, Roto, Crop, CopyRectangle  are by
Alexandre Gauthier.

Transform and CornerPin are by Frederic Devernay and Alexandre Gauthier.

Deinterlace/yadif was first ported to OFX by [George Yohng](http://yohng.com) and rewritten by Frederic Devernay when yadif was relicensed to LGPL.
