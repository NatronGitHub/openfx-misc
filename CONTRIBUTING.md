# Contributing to openfx-misc

openfx-misc is a set of OpenFX image-processing plug-ins in C++, written mainly
for [Natron](https://natrongithub.github.io/) but usable in any OpenFX host. It
is licensed under the GPL, version 2 or later; new source files start with the
header in `gpl-header-c.txt`.

This file covers what is specific to this repository. The general rules
(pull requests, commits, reviews, issues, CI) are those of all the Natron
repositories, in the
[Natron Maintainer Guide](https://natron.readthedocs.io/en/rb-2.6/maintainers/guidelines.html).
In particular:

- [Pull requests](https://natron.readthedocs.io/en/rb-2.6/maintainers/guidelines.html#pull-requests),
  [Commits](https://natron.readthedocs.io/en/rb-2.6/maintainers/guidelines.html#commits) and
  [Descriptions and the CHANGELOG](https://natron.readthedocs.io/en/rb-2.6/maintainers/guidelines.html#descriptions-and-the-changelog):
  every pull request ends with a `### CHANGELOG` section; this repository has no
  changelog file.
- [Review standards](https://natron.readthedocs.io/en/rb-2.6/maintainers/guidelines.html#review-standards):
  the C++ Core Guidelines.
- [C++ and Python versions](https://natron.readthedocs.io/en/rb-2.6/maintainers/guidelines.html#c-and-python-versions):
  the code compiles as both C++17 and C++20.
- [OpenFX specification and ABI](https://natron.readthedocs.io/en/rb-2.6/maintainers/guidelines.html#openfx-specification-and-abi):
  check the [OpenFX specification](https://openfx.readthedocs.io) (and the
  headers of `openfx/include`) for any code that touches the OFX API, and the
  plug-ins must keep working on OFX 1.4 hosts.
- [Code (plug-ins)](https://natron.readthedocs.io/en/rb-2.6/maintainers/guidelines.html#code-plug-ins):
  look in openfx-supportext first, and use `OFXS_PI`, never `M_PI`.
- [Tests](https://natron.readthedocs.io/en/rb-2.6/maintainers/guidelines.html#tests)
  and [Differences between the repositories](https://natron.readthedocs.io/en/rb-2.6/maintainers/guidelines.html#differences-between-the-repositories).

## Getting the sources

    git clone https://github.com/NatronGitHub/openfx-misc.git
    cd openfx-misc
    git submodule update --init --recursive

Two submodules are needed:

- `openfx/`: the OFX API headers, the C++ Support library (`openfx/Support`),
  HostSupport and the test host `hostDemo`, and the CMake helpers
  (`openfx/cmake/OpenFX.cmake`).
- `SupportExt/` ([openfx-supportext](https://github.com/NatronGitHub/openfx-supportext)):
  helpers shared by many plug-ins (`ofxsMacros.h`, `ofxsCoords.h`,
  `ofxsTransform3x3`, `ofxsGenerator`, `ofxsMaskMix.h`, `ofxsLut`,
  `ofxsMultiPlane`, `ofxsRGBAProcessing.h`, `ofxsNonFinite.h`, the OpenGL
  interacts, `ofxsThreadSuite`...). Before writing a new helper, check whether
  SupportExt has it; a helper that more than one plug-in could use goes there,
  not in `Misc/`.

## Building

CMake is the only build system (3.21 or later; out-of-tree builds only), with the
Ninja generator (`sudo port install ninja` on macOS, `ninja-build` with apt or dnf,
`pacman -S ${MINGW_PACKAGE_PREFIX}-ninja` in MSYS2; without Ninja, drop `-G Ninja`:
CMake's default generator works too):

    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build -j$(nproc)            # macOS: -j$(sysctl -n hw.ncpu)
    cmake --install build --prefix <prefix>   # installs into <prefix>/OFX/Plugins

Use `--prefix /usr` on Linux and `--prefix /Library` on macOS for the standard
OpenFX plug-in directories. The main options (all of them are described in the
[README](README.md#using-cmake) and at the top of `CMakeLists.txt`):

| Option | Effect |
|---|---|
| `CMAKE_BUILD_TYPE` | `Release` (default), `Debug` (adds `-Wall -Wextra`, and the debug-only plug-ins with a single-configuration generator such as Ninja; never in Xcode or Visual Studio projects) or `RelWithDebInfo` |
| `OFX_CXX_STANDARD` | `17` (default) or `20` |
| `OFX_USE_OPENMP` | OpenMP in the CImg plug-ins and DenoiseSharpen (default `ON`) |
| `OFX_PLUGIN_BUNDLES` | `COMBINED` (default: Misc, CImg, Shadertoy) or `SEPARATE` (one bundle per plug-in directory) |
| `OFX_DEPLOY_BUNDLES` | copy the non-system libraries into the bundles at install |
| `BUILD_MISC`, `BUILD_CIMG_PLUGINS`, `BUILD_SHADERTOY` | which bundles to build (default `ON`) |
| `BUILD_TESTING`, `BUILD_DEBUGPROXY` | the Test and DebugProxy bundles (default: `ON` in Debug builds) |
| `BUILD_TEMPLATES` | the Templates bundle (default `OFF`): builds the model plug-ins of `Templates/`, to check that they still compile; not meant to be installed |
| `FFT`, `OFX_LICENSE` | the FFT of the CImg plug-ins (`pocketfft`, `pow2`, `fftw3`), and `GPL` or `COMMERCIAL` (no FFTW) |
| `USE_OSMESA`, `OSMESA_PATH`, `LLVM_PATH` | Shadertoy CPU rendering with OSMesa |
| `OFX_BUILD_HOSTDEMO` | also build openfx's `hostDemo` into `<prefix>/bin`, for the tests below |
| `OFXMISC_SUPPORTEXT_DIR` | build with another openfx-supportext checkout |

For Xcode or Visual Studio, let CMake generate the project (`-G Xcode`,
`-G "Visual Studio 17 2022"`); there are no hand-written IDE projects.

The CMake build uses the shared helpers of openfx (`add_ofx_plugin`,
`ofx_plugin_bundle_group`, `ofx_plugin_resources`, `ofx_target_openmp`,
`ofx_deploy_bundle`) and SupportExt (`supportext_add_sources`). Don't copy or
fork them: report a missing feature to
[openfx](https://github.com/NatronGitHub/openfx) or
[openfx-supportext](https://github.com/NatronGitHub/openfx-supportext).

## Layout

- **One directory per plug-in** (e.g. `Invert/`), with its sources and its
  icons, named after the plug-in identifier (`net.sf.openfx.Invert.png` and
  `.svg`). A directory may hold several plug-ins (e.g. `Merge/`,
  `ColorTransform/`) and PyPlugs (`.py`, `.gizmo` and their icons).
- **Three combined bundles:**
  - `Misc.ofx.bundle`: every plug-in directory at the top level (its
    `Info.plist` and shared files are in `Misc/`);
  - `CImg.ofx.bundle`: the plug-ins in `CImg/<Name>/` (`CImg<Name>.cpp`), built
    on the `CImgFilter.h` and `CImgOperator.h` base classes and on `CImg.h`;
  - `Shadertoy.ofx.bundle`: Shadertoy (OpenGL, with an optional OSMesa CPU
    renderer).
- **Developer bundles:** `Test/` (TestRender, TestPosition, TestGroups,
  TestOpenGL, TestHostBehaviour: they exercise host features; every
  `Test/*.cpp` goes into Test.ofx.bundle) and
  `DebugProxy/` (wraps the plug-in binary given by `OFX_DEBUGPROXY_BINARY`
  and logs its calls).
- `Templates/`: model plug-ins (SimpleFilter, MixableFilter, MaskableFilter) to
  copy when starting a new one. `-DBUILD_TEMPLATES=ON` builds them (the weekly
  CI does), so that they keep compiling.
- `cmake/OFXMiscPlugins.cmake`: the plug-in table (below).
- `README-hosts.txt`: what each host supports, and its quirks.
- `TODO.md`: planned enhancements and missing nodes.

## Adding a plug-in

1. Create its directory, with the sources and the icons
   (`<pluginIdentifier>.png` and `.svg`). Start from a small plug-in of the same
   kind, or from `Templates/`.
2. Add one `ofxmisc_plugin()` line to `cmake/OFXMiscPlugins.cmake`, in its
   bundle's section: its name, `ID` (the plug-in identifier, or the identifier
   prefix plus the directory name if the directory has several plug-ins), the
   SupportExt `COMPONENTS` its sources use, and the flags it needs (`PYPLUGS`,
   `OPENMP`, `FFT`, `LINK_GL`, `DEBUG_ONLY`; see the comment at the top of
   that file). That line alone defines its sources (`<dir>/*.cpp`), its
   resources (`<dir>/*.png`, `.svg`, `.py`, `.gizmo`, `.nps`) and its bundles.
   The configure fails if a directory registers a plug-in but has no line in
   the table.
3. Add it to the plug-in list of `README.md`, in its section, in alphabetical
   order (CI checks both, before the build, with
   `.github/tools/plugin-table.py check-readme .`; the weekly run checks the
   list too, since a pull request that changes only `README.md` runs no CI).

The plug-in counts that the tests check (the bundles of `smoketest.sh`, the
"separate bundles" job of `nightly.yml`) are counted in the sources by
`.github/tools/plugin-table.py counts`: there is nothing to update.

## Plug-in structure

The plug-ins use the OFX C++ Support library (namespace `OFX`):

- Each plug-in defines `kPluginName`, `kPluginGrouping`, `kPluginDescription`,
  `kPluginIdentifier` (e.g. `net.sf.openfx.Invert`), `kPluginVersionMajor` and
  `kPluginVersionMinor`.
- It has an `ImageEffect` subclass (`render`, `isIdentity`,
  `getRegionOfDefinition`, `changedParam`, `changedClip`...), usually with a
  templated `ImageProcessor` specialized by pixel type and number of
  components.
- Its factory is declared with `mDeclarePluginFactory(...)`: `describe` and
  `describeInContext` define the clips and parameters, `createInstance` creates
  the effect. It is registered with
  `static XFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor); mRegisterPluginFactoryInstance(p)`.
  One source file may register several plug-ins (e.g. `Merge/Merge.cpp`).
- A plug-in that keeps an older major version for saved projects uses
  `mDeclarePluginFactoryVersioned(...)`: the factory is a template on the
  major version, its `describe` calls
  `desc.setIsObsolete(majorVersion < kPluginVersionMajor)` (hosts then hide
  the old version from their menus but still load it for old projects), and
  each major is registered (see `AdjustRoD/AdjustRoD.cpp`). The two majors
  share the code; the old one keeps its parameters, defaults and output.
- Parameter descriptions and hints describe the plug-in's own behaviour.

## Versions and saved projects

Saved projects must keep loading and rendering as they did. In openfx-misc:

- Compare with the version that shipped in Natron 2.5.0:
  `git show Natron-2.5.0:<file>`. A version that is not in that tag hasn't
  been released, and is fixed in place.
- A plain bug fix (plainly wrong output), or a new parameter whose default
  keeps the old output: a minor version bump.
- On a major version that shipped in Natron 2.5.0, an incompatible change, or
  a changed default or legitimate behaviour (Natron saves only the values that
  differ from the defaults, so a new default changes old projects): a new
  major version, with the old one still registered and obsolete, as above.
- Parameters are defined in the order that `tests/nuke/test_param_order.py`
  checks; inserting a new parameter is fine (OFX gives no access by index).

The rules shared with the other plug-in repositories are in the "Saved
projects" row of
[Differences between the repositories](https://natron.readthedocs.io/en/rb-2.6/maintainers/guidelines.html#differences-between-the-repositories).

## Compile flags and hosts

The plug-ins are compiled with `OFX_EXTENSIONS_NATRON`, `OFX_EXTENSIONS_NUKE`,
`OFX_EXTENSIONS_VEGAS`, `OFX_EXTENSIONS_TUTTLE` and `OFX_SUPPORTS_OPENGLRENDER`
defined (openfx's CMake options of the same names, all `ON` by default).
The host-specific code (multiview, multiplane, Natron properties) is guarded by
these macros, and must also work on hosts that don't have the extension, or
only part of OFX. `README-hosts.txt` records each host's support and quirks,
each with its source. For example, DaVinci Resolve ignores
`kOfxParamPropDefaultCoordinateSystem`: use SupportExt's
`ofxsParamHelpers.h` for normalised defaults.

Debug builds use `-Wall -Wextra`; new code should compile without warnings.

## CImg.h and openfx-gmic

The CImg plug-ins use the same `CImg.h` as
[openfx-gmic](https://github.com/NatronGitHub/openfx-gmic), which is the source
of truth:

- `CIMGVERSION` in `CImg/CImgVersion.mk` is the CImg commit of the tag of
  openfx-gmic's `GMICVER`.
- `CImg/patches/cimg-*.sh` are verbatim copies of openfx-gmic's
  `patches/cimg-*.sh`, applied in the order of its `CIMG_PATCHES`;
  `CIMG_PATCHES_FROM` records the openfx-gmic commit they come from. Fix or
  update a patch in openfx-gmic first, then copy it here.
- The CMake configure downloads `CImg.h` at that commit, checks its SHA-256
  (`CIMG_SHA256`), and applies the patches. It also downloads CImg's
  `plugins/inpaint.h` at that commit, checks it against `INPAINT_SHA256`, and
  patches it with `CImg/Inpaint/inpaint.h.patch`. `CImg.h` is the same for every `FFT`: CImg has
  pocketfft support itself (`cimg_use_pocketfft`), and includes
  `pocketfft_hdronly.h`, which comes from SupportExt's `supportext_pocketfft()`,
  as in openfx-gmic: its pin and its patches are in SupportExt
  (`cmake/pocketfft.cmake`, `cmake/pocketfft-patches/`). `CImg/` must contain
  no `pocketfft_hdronly.h`, since `CImg.h` would include a copy next to it
  before SupportExt's: delete any copy (and any `pocketfft_hdronly.h.orig` or
  `Licence_pocketfft.txt` there).

To check that they still match openfx-gmic's master, run
`.github/tools/check-cimg-patches.sh [REF]` from the top of the source tree
(the weekly CI runs it too). It reads `GMICVER` and `CIMG_PATCHES` from openfx-gmic's `gmic_sources.txt`
(or its `Makefile`, for an older REF that has no `gmic_sources.txt`), and
compares them with `CImg/CImgVersion.mk`. If they
differ, update the version and the patches together, in one pull request.
openfx-gmic may have no patch scripts left: the check accepts that only when
its `CIMG_PATCHES` is empty. The `FFT` choices
(pocketfft by default) and the offline configure are in README.md,
[CImg.h and FFT](README.md#cimgh-and-fft).

## Tests

The tests use openfx's `hostDemo`: configure with `-DOFX_BUILD_HOSTDEMO=ON`
(and `-DBUILD_TESTING=ON` for the Test bundle), then `cmake --install` into a
prefix. Run the tests that cover your change locally; the CI of each pull
request runs the full suites, except for a pull request that changes only
files that CI doesn't read (such as `tests/nuke` or the documentation), which
starts no CI run, and for one labelled `ci:skip`, tested locally, which runs
only the jobs that its changes need.

- `.github/tools/loadtest.sh <prefix>`: loads every bundle and lists its
  plug-ins (identifier and version), checking for duplicates and missing
  PyPlugs.
- `.github/tools/smoketest.sh [--quick] [--only REGEX] [-j N] [--ofx14] <prefix>`:
  describes and renders every plug-in (every identifier and major version) with
  its default parameters. SupportExt's CI also runs it, so keep its interface
  stable.
- `.github/tools/rendertest.sh [-j N] <prefix>`: checks the output values of
  selected renders; `RENDERTEST_ONLY=<regex>` runs some of them, and `-j N` (or
  `RENDERTEST_JOBS=N`) runs N test cases at a time, with the same output and exit
  status as one at a time. Add a case for each fix, and a `-m <major>` case for
  an obsolete major version, to the file of its plug-in,
  `.github/tools/rendertest.d/<Plugin>.sh`, a new file for a plug-in that has
  none: a pull request edits only the files of its plug-ins. `<Plugin>` is the
  last part of the plug-in's identifier, without a final `Plugin`, with a
  `CImg` prefix moved to the end, and with a capital first letter
  (`net.sf.openfx.MergePlugin`: `Merge.sh`, `net.sf.cimg.CImgBlur`:
  `BlurCImg.sh`). A file unsets the variables it sets, and relies only on what
  `rendertest.sh` defines (`shadertoy_bundle`, `RENDERTEST_MERGE_ALL`, and
  the functions `_stage_inputs` and `_tile_renders`, the tiles of the
  transform plug-ins).
  `RENDERTEST_KEEP=<dir>` (an empty or new directory) keeps each render's
  `--report` JSON (with its output CRC32s) and status under `<dir>`, and
  `RENDERTEST_KEEP_IMAGES=1` its output images too.
- `.github/tools/crc-compare.sh <old_prefix> <new_prefix> [regex]`: runs
  `rendertest.sh` on both prefixes and fails if any output CRC32 differs. Use
  it to check that a refactoring or a build change keeps every output
  bit-identical; its header describes the results and exit statuses.
- `tests/nuke`: compares plug-ins with a reference host, pixel by pixel, and
  checks their parameter order; local only, see `tests/nuke/README.md`. The
  cases of a plug-in are in its own module, `tests/nuke/cases/<Plugin>.py`
  (with its known differences and the titles of their issues; its name is
  given in `tests/nuke/README.md`), and the shared images and helpers in
  `tests/nuke/cases/common.py`: a pull request edits only the modules of its
  plug-ins.
- The tests that run the plug-ins in Natron (NatronRenderer, its Python API or
  Natron projects) are in Natron-Tests, under `plugins/openfx-misc/`
  (https://github.com/NatronGitHub/Natron-Tests/tree/master/plugins/openfx-misc),
  where they run on the plug-ins bundled with Natron. A fix that needs such a
  test adds it there, in a Natron-Tests pull request of its own that is linked
  from the fix and merged after it, and runs it locally on the fix's build
  (`OFX_PLUGIN_PATH=<prefix>/OFX/Plugins`), with and without the fix, before
  its push; its README gives the command.
- `.github/tools/bundlediff.sh <dir_a> <dir_b>`: compares two sets of installed
  bundles (files, resources, exported symbols, linked libraries, registered
  plug-ins), e.g. before and after a build change.
- `.github/tools/tests/regression/check-cimg-patches-test.sh`: tests
  `check-cimg-patches.sh` offline, with stub `curl` and `git`.
- `.github/tools/tests/regression/crc-compare-test.sh`: tests `crc-compare.sh`
  offline, on hand-made kept renders (a stub `rendertest.sh`), including two
  renders with the same label.
- `.github/tools/check-cuda.sh ON|OFF <prefix> <hostDemo>`: checks that installed
  bundles have CUDA kernels and declare CUDA, or neither (`OFXMISC_GPU_CUDA`); no
  GPU is needed. No CI runner has an NVIDIA GPU: test a change of the GPU renders on
  one with `RENDERTEST_GPU=cuda RENDERTEST_GPU_MIN=527 .github/tools/rendertest.sh <prefix>`,
  on a build with `-DOFXMISC_GPU_CUDA=ON -DOFX_BUILD_HOSTDEMO=ON -DOFX_HOSTSUPPORT_CUDA=ON`.
  The minimum is the one of the OpenCL renders in `ci.yml`: a CUDA render that fails is
  done again on the CPU, with the right result, and only the count shows it.
- `.github/tools/tests/regression/rendertest-gpu-devices-test.sh`: tests that
  rendertest.sh stops when `RENDERTEST_GPU` asks for a device that hostDemo
  doesn't have, and fails when no render was done on the GPU, and tests its
  `noretry`, `gpuframes=`, `gputol=` and `gputies=`, offline.
- `.github/tools/tests/regression/watchdog-test.sh`: tests the Windows time
  limit of `lib.sh` (`run_with_watchdog`, `kill_tree`) on Linux or macOS, with
  stub `ps` and `taskkill` (bash 5.1 or later).
- `python3 -m pytest doc/test_tutorial_project.py` (or
  `python3 doc/test_tutorial_project.py`): tests `doc/tutorial_project.py`, the
  helpers of the scripts that make the tutorials' Natron projects
  (`<Plugin>/doc/*tutorial/make_project.py`), on stand-ins for Natron's objects,
  and checks that each of those scripts finds them; local only. Run it after a
  change to those scripts, and run the changed script itself with
  NatronRenderer, as its tutorial says.

The test suites are moving to the `functional/` and `regression/` layout of
the [Tests](https://natron.readthedocs.io/en/rb-2.6/maintainers/guidelines.html#tests)
rules: a functional test checks a contract (the OFX specification, a
parameter's meaning), a regression test reproduces one past bug and names its
issue. Every test says what it checks and why.

## Overlays

- A V1 overlay (`kOfxImageEffectPluginPropOverlayInteractV1`) draws only with
  OpenGL; a V2 overlay (`kOfxImageEffectPluginPropOverlayInteractV2`) draws
  only with the OFX DrawSuite.
- Keep an overlay's OpenGL code, and add a DrawSuite version where possible,
  sharing the drawing code (e.g. through `OFX::DrawArgs::getDrawContext()`).
  Register with `setOverlayInteractDescriptorV2(desc, true)` when `draw()` has
  its own OpenGL path.
- Shadows stay in the OpenGL drawing; DrawSuite elements get their shadows from
  the host.

How Natron uses the two kinds of overlay is described in
[OpenFX host](https://natron.readthedocs.io/en/rb-2.6/maintainers/openfx-host.html).
