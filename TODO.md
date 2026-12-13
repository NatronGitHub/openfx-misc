### Enhancements to existing nodes

#### Grade

The Normalize button should only compute the white and black points from values where the mask is non-zero, see https://forum.natron.fr/t/how-to-normalize-z-pass-from-blender-3d/1885/7

#### ZDefocusCImg

Test in a host (Natron) with a depth map and a DiscBlades bokeh kernel.

Faster renders and better bokeh, in order of priority (the numbers in brackets are the
references of [CImg/ZDefocus/ZDefocus.md](CImg/ZDefocus/ZDefocus.md); the published speeds come
from the papers or slides, each on its own hardware, and were not re-measured):

1. **A GPU path for the layered method,** through the OFX OpenGL render suite
   (`kOfxImageEffectPropOpenGLRenderSupported`), with the CPU path as the fallback: the same
   model and quality, and the current tests stay the reference. Per slice, separable passes or
   GPU FFTs, then the coverage normalization and the over merge. No published timing applies.
   Natron uses OpenGL renders; Resolve does not (README-hosts.txt) and would need the CUDA,
   OpenCL or Metal paths of `ofxGPURender.h`. Effort: 2 to 3 weeks.
2. **Highlight scatter on top of the slices:** scatter only the bright pixels as bokeh sprites,
   as Blender EEVEE (GPL-2.0-or-later, copyable) does after Abadie [40, 2018]. It improves the
   bokeh, the one area where the game methods look better. Effort: about 1 week.
3. **A tiled scatter-as-gather fast preview mode** (Sousa [34, 2013], Jimenez [35, 2014], Abadie
   [40, 2018]): near and far fields, min/max CoC tiles with dilation, a ring or spiral gather at
   half resolution, and (Abadie) a scatter of the highlights, hole filling and a bokeh lookup
   table. No banding and better highlights; partial occlusion about equal (the hidden background
   is guessed from neighbours, as Fill Foreground does); fine detail and exact kernel energy are
   lost at large radii. Published speeds: Abadie 1.59 to 5.50 ms at 1080p on a PS4 Pro (slides
   134-148), Jimenez 1.27 ms on Xbox One (slide 132, resolution not stated), Sousa 0.52 ms for
   the reconstruction filter at 1080p on an AMD 7970 (slide 54). Tiles need a margin of the
   maximum CoC. Code: Blender EEVEE (GPL-2.0-or-later), O3DE (Apache-2.0 or MIT), Filament
   (Apache-2.0, ideas only). Effort: 3 to 5 weeks for a full-quality port with the CPU fallback
   and tests.
4. **Summed-area tables** (Crow, SIGGRAPH 1984, https://doi.org/10.1145/964965.808600; Hensley et
   al., Eurographics 2005, https://doi.org/10.1111/j.1467-8659.2005.00880.x; Kosloff, Tao and
   Barsky [27, 2009], 45 frames per second with two layers at 800x600 on an ATI HD4870), only for
   a box or Gaussian-like preview: a box blur becomes O(1) per pixel and three boxes approximate
   a Gaussian, but the Disc loses its round shape; the sums need double precision or per-tile
   offsets on large frames. Effort: about 1 week.
5. **Separable and low-rank kernels** for shaped apertures without the FFT, mainly on the GPU:
   polygonal apertures from box passes (McIntosh et al. [30, 2012]), low-rank approximations
   (McGraw [37, 2015]), circular bokeh from complex separable kernels (Garcia [39, 2017]; its
   kernel generator is MIT, github.com/kecho/CircularDofFilterGenerator); Bevy has a two-pass
   hexagonal blur (MIT or Apache-2.0). On the CPU the Disc is already O(r) per pixel. Effort:
   2 to 4 days per kernel type.
6. **Not planned:**
   - Laplacian kernel splatting (Leimkühler et al. [42, 2018]) works on one image plus depth,
     with arbitrary PSFs and no banding, but is GPU-only in the paper (65.9 to 163 ms at
     1024x1024 on a GTX 980 Ti, about 20 s of precomputation per PSF). Effort: about 4 weeks.
   - The multi-layer methods (Lee et al. [28, 2010], Schedl and Wimmer [31, 2012], Selgrad et
     al. [38, 2015], Franke et al. [43, 2018]; Jeong et al., IEEE TVCG 28(2), 2022,
     https://doi.org/10.1109/TVCG.2020.3014474) need hidden layers or geometry from a renderer,
     which no host provides as inputs.
   - Neural and hybrid methods (BokehMe [68, 2022], [75, 2025], MPIB [69, 2022], Dr.Bokeh
     [74, 2024]) need a network runtime and weights in the bundle, a whole-image context (tiles
     differ), fixed resolutions and GPU memory; BokehMe and MPIB are Apache-2.0 (ideas only),
     Dr.Bokeh has no licence. They are quality references for the hidden-background fill.

Code to learn from (openfx-misc is GPLv2-or-later: MIT, BSD, CeCILL 2.1, CeCILL-B and
GPL-2.0-or-later code can be copied; Apache-2.0, LGPL-3.0+ and GPL-3.0 code only as ideas; no
non-commercial or unlicensed code):

- Blender's compositor Defocus node (GPL-2.0-or-later,
  `source/blender/nodes/composite/nodes/node_composite_defocus.cc`): a per-pixel gather whose min
  rule prevents leakage but also partial occlusion. Its physical CoC formula (f-stop, focal
  length, sensor) would make a lens-based Math mode, and its bokeh kernel generator (blades,
  rotation, roundness, catadioptric, lens shift) is reusable.
- Godot's `bokeh_dof.glsl` (MIT): a golden-angle spiral gather (Gustafsson [41, 2018]), a fast
  draft-render preview instead of the Gaussian.
- G'MIC `fx_tk_dof` (CeCILL-B): background inpainting behind the foreground before the blur.
- GEGL `gegl:lens-blur` and `gegl:variable-blur` (LGPL-3.0-or-later, ideas only): exponential
  highlight weighting, level spacing with a gamma.
- BokehMe's classical renderer (Apache-2.0, ideas only): soft scattered discs, a gamma round trip
  for the highlights, and a dilated defocus map to find the depth edges.

#### ImageStatistics

Should be maskable, so that it can be used to compute statistics over an image area. Note that when analysing a sequence, the msk may be different at each frame.

#### Shadertoy

- upgrade to Shadertoy 0.9.1:
   - support WebGL 2.0 / OpenGL ES 3.0
     (https://www.khronos.org/registry/OpenGL/specs/es/3.0/GLSL_ES_Specification_3.00.pdf
      and pages 4 and 5 of
      https://www.khronos.org/files/opengles3-quick-reference-card.pdf )
      GLSL 3.30 https://www.khronos.org/registry/OpenGL/specs/gl/GLSLangSpec.3.30.pdf
      Note that this probably means we have to switch to an OpenGL Core profile,
      so the host must give us an OpenGL Core context.
      See also: https://shadertoyunofficial.wordpress.com/2017/02/16/webgl-2-0-vs-webgl-1-0/
- add multipass support (using tabs for UI as in shadertoys)
- synthclipse-compatible comments http://synthclipse.sourceforge.net/user_guide/fragx/commands.html
- use .stoy for the presets shaders, and add the default shadertoy uniforms at the beginning, as in http://synthclipse.sourceforge.net/user_guide/shadertoy.html
- ShaderToy export as in synthclipse http://synthclipse.sourceforge.net/user_guide/shadertoy.html
- add the following WebGL-compatibility code at the beginning of each shader, and replace `uniform` with `parameter` for all tunable parameters:
```
#if __VERSION__ == 300
#define texture2D texture
#define textureCube texture
#define parameter
#else
#define in varying
#define out varying
#define parameter uniform
#endif
```

### Missing Nuke-like nodes

Create OpenFX equivalents to the following Nuke nodes:

- Channel group
  - *Copy*
- Color group
  - *Sampler* (+sampler along a segment)
- Filter group
  - *Glow*

