# ***** BEGIN LICENSE BLOCK *****
# This file is part of openfx-misc <https://github.com/NatronGitHub/openfx-misc>,
# Copyright (C) 2013-2018 INRIA
#
# openfx-misc is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# openfx-misc is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with openfx-misc.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
# ***** END LICENSE BLOCK *****
########################################################################
# The build of the openfx-misc bundles (CMake is the only build system):
# - Misc.ofx.bundle, CImg.ofx.bundle (BUILD_CIMG_PLUGINS) and Shadertoy.ofx.bundle
#   (BUILD_SHADERTOY);
# - by default in Debug builds only: Test.ofx.bundle and the functional ctests (BUILD_TESTING), and
#   DebugProxy.ofx.bundle (BUILD_DEBUGPROXY);
# assembled in <build>/Plugins and installed by "cmake --install" into
# ${CMAKE_INSTALL_PREFIX}/OFX/Plugins (openfx's PLUGIN_INSTALLDIR): use --prefix /usr (Linux) or
# /Library (macOS) for the standard OpenFX plug-in directories.
# -DOFX_PLUGIN_BUNDLES=SEPARATE (openfx's option) builds instead one bundle per plug-in directory,
# named after its OFX identifier (e.g. net.sf.openfx.Invert.ofx.bundle): see
# the plug-in table, cmake/OFXMiscPlugins.cmake (adding a plug-in = one line there).
#
# Options:
#   -DCMAKE_BUILD_TYPE=Release|Debug|RelWithDebInfo (default: Release)
#   -DOFX_CXX_STANDARD=17 (default) or 20
#   -DOFX_USE_OPENMP=ON|OFF (default ON): OpenMP in the CImg plug-ins and DenoiseSharpen
#      Apple clang uses MacPorts' libomp (port install libomp).
#   -DOFX_DEPLOY_BUNDLES=ON: at install, copy the non-system libraries into the bundles
#      (macOS: osxDeploy.sh; needs gsed)
#   -DBUILD_CIMG_PLUGINS=OFF, -DBUILD_SHADERTOY=OFF, -DBUILD_MISC=OFF (e.g.
#      -DBUILD_MISC=OFF -DBUILD_CIMG_PLUGINS=OFF builds only Shadertoy.ofx.bundle)
#   -DOFX_PLUGIN_BUNDLES=COMBINED (default) or SEPARATE: the combined bundles above, or one bundle
#      per plug-in directory (cmake/OFXMiscPlugins.cmake), which replaces them (the
#      two sets have the same plug-ins: a host must not load both). With SEPARATE, Debug builds
#      also have Misc.ofx.bundle, with TestRender only (as Test.ofx.bundle).
#   -DOFXMISC_STANDALONE_BUNDLES="DenoiseSharpen;NoOp": with COMBINED, also build these Misc
#      plug-ins as their own bundle (net.sf.openfx.DenoiseSharpen.ofx.bundle, install component
#      DenoiseSharpen; net.sf.openfx.NoOpPlugin.ofx.bundle, component NoOp), for the binary
#      releases. Their plug-ins are also in Misc.ofx.bundle, with the same identifiers and
#      versions: a host must not load both (install one or the other).
#   -DOFXMISC_ARM64X=ARM64|ARM64EC -DOFXMISC_ARM64X_DIR=<dir> (MSVC): Arm64X plug-ins, from an ARM64
#      build then an Arm64EC build (cmake/OFXMiscArm64X.cmake; .github/tools/msvc-build.sh arm64x)
#   -DOFX_LICENSE=GPL (default) or COMMERCIAL (Natron's NATRON_LICENSE, as in
#      openfx-gmic): COMMERCIAL builds refuse FFT=fftw3 (FFTW is GPL)
#   -DFFT=pocketfft|pow2|fftw3: the FFT of the CImg plugins: pocketfft
#      (default: header-only, downloaded), pow2 (CImg's own FFT, images padded to a power of two:
#      slower), or fftw3 (opt-in, GPL only: FFTW >= 3.3.5, found with pkg-config)
#   -DOFXMISC_GPU_CUDA=ON (default OFF; not on macOS): the plug-ins that render on the GPU also
#      render with CUDA. Needs a clang 18 or later with the NVPTX target, which compiles their
#      kernels into PTX at build time, whatever the C++ compiler: -DSUPPORTEXT_CUDA_CLANG=<clang++>,
#      else the C++ compiler or the clang++ on the PATH; configure fails without one. No CUDA
#      Toolkit, at build time or at run time: the NVIDIA driver is loaded by the first CUDA render
#   -DBUILD_TESTING=ON|OFF (the Test bundle and the functional ctests, tests/formulas and
#      MatchGrade/tests; MatchGrade's Pitié checks need a Python 3 with NumPy, and its
#      OpenColorIO comparisons OpenColorIO, found by its CMake package or its pkg-config file),
#   -DMATCHGRADE_REQUIRE_NUMPY=ON (default OFF): with BUILD_TESTING, fail at configure time when
#      Python3_EXECUTABLE has no NumPy (or no Python 3 is found), instead of leaving out MatchGrade's
#      Pitié checks
#   -DMATCHGRADE_REQUIRE_OCIO=ON (default OFF): with BUILD_TESTING, fail at configure time when
#      OpenColorIO is not found, instead of building MatchGrade's tests without its comparisons
#   -DBUILD_DEBUGPROXY=ON|OFF (default: ON in Debug builds)
#   -DBUILD_TEMPLATES=ON (default OFF): the Templates bundle, the model plug-ins of Templates/
#      (developers and CI only: it checks that they still compile; not for installation)
#   -DUSE_OSMESA=ON: Shadertoy CPU rendering with a mangled
#      OSMesa in OSMESA_PATH (default /opt/osmesa) and LLVM in LLVM_PATH (default /opt/llvm).
#      MSVC: the CMake config of an osmesa-install MSVC archive (find_package(OSMesa CONFIG):
#      in OSMESA_PATH, the archive's osmesa/ directory, or CMAKE_PREFIX_PATH), with
#      CMAKE_MSVC_RUNTIME_LIBRARY set to its CRT (windows-msvc-mt: MultiThreaded,
#      windows-msvc-md: MultiThreadedDLL). The CPU Driver menu lists the Gallium drivers that a
#      link test finds in that OSMesa (softpipe, llvmpipe, swr)
#   -DOSMESA_PKGCONFIG_STATIC=ON (default OFF; not used by MSVC): with USE_OSMESA and
#      OSMESA_PATH's osmesa.pc, link the static libMangledOSMesa32.a with all the flags of
#      "pkg-config --static" (its Libs.private, e.g. -lsynchronization -lws2_32 on Windows), as
#      the binary releases (release.yml) do with osmesa-install's OSMesa. Off: the flags of
#      "pkg-config --libs" (the osmesa.pc of a Natron SDK may have Libs.private with paths of the
#      machine that built it).
#   -DOSMESA_LICENSES_DIR=<dir> (default empty): with USE_OSMESA, the license texts of the OSMesa
#      and LLVM linked statically into Shadertoy (e.g. osmesa-install's licenses/), installed into
#      Shadertoy.ofx.bundle/Contents/Resources/licenses (the binary releases need them)
#   --prefix /usr (Linux) or /Library (macOS) at install: the bundles go to <prefix>/OFX/Plugins
#   -DPLUGIN_INSTALLDIR=<dir>: where the bundles go, relative to CMAKE_INSTALL_PREFIX (OFX/Plugins)
#   -DOFX_BUILD_HOSTDEMO=ON (default OFF): also build openfx's test host hostDemo (openfx's
#      BUILD_EXAMPLE_HOSTS) and install it into <prefix>/bin, for the CI's render tests
#      (.github/tools/rendertest.sh and smoketest.sh). Needs the system expat (openfx's
#      HostSupport): libexpat1-dev, MSYS2 mingw-w64-ucrt-x86_64-expat, vcpkg expat; on macOS,
#      the SDK's or MacPorts' expat. If expat is missing, openfx's configure error suggests
#      -DOFX_BUILD_HOSTSUPPORT=OFF: here, turn off OFX_BUILD_HOSTDEMO, OFX_PYTHON_BINDINGS and
#      openfx's OFX_HOSTSUPPORT_* options instead (they set that)
#   -DOFX_PYTHON_BINDINGS=ON (default OFF; an openfx option): also build openfx's ofxh Python
#      module with the bundles (<build>/openfx/HostSupport/python; not installed), for
#      tests/nuke/test_sampler.py; it needs HostSupport and its expat, as hostDemo does, and
#      nanobind 2 or later (-Dnanobind_DIR=<its cmake folder>)
#   -DOFXMISC_SUPPORTEXT_DIR=<dir>: the openfx-supportext sources to build with (default: the
#      SupportExt submodule), e.g. a SupportExt pull request in SupportExt's CI
########################################################################
IF(${CMAKE_SOURCE_DIR} STREQUAL ${CMAKE_BINARY_DIR})
MESSAGE(FATAL_ERROR "Prevented in-tree built. This is bad practice.")
ENDIF(${CMAKE_SOURCE_DIR} STREQUAL ${CMAKE_BINARY_DIR})

########################################################################
# Project setup
########################################################################
CMAKE_MINIMUM_REQUIRED(VERSION 3.21...3.31) # 3.21: openfx's cmake/OpenFX.cmake; policies up to 3.31 (CMP0177)
# macOS: the bundles load on macOS 14 and later (Natron 2.6) by default. -DCMAKE_OSX_DEPLOYMENT_TARGET,
# or the MACOSX_DEPLOYMENT_TARGET environment variable (which CMake reads at the first configure),
# overrides it: the default is only set when neither is given (nor a toolchain file or a
# cross-compiling CMAKE_SYSTEM_NAME), as openfx does. It must be set before the first project(),
# which reads it (openfx's cmake/OpenFX.cmake is included later and can't set it).
if(CMAKE_HOST_APPLE AND NOT CMAKE_TOOLCHAIN_FILE AND (NOT CMAKE_SYSTEM_NAME OR CMAKE_SYSTEM_NAME STREQUAL "Darwin") AND NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET AND "$ENV{MACOSX_DEPLOYMENT_TARGET}" STREQUAL "")
  set(CMAKE_OSX_DEPLOYMENT_TARGET 14.0 CACHE STRING "Minimum macOS version")
endif()
PROJECT(OpenFXMisc CXX)

# ========================== build platform ==========================

MESSAGE (STATUS "  Platform:")
MESSAGE (STATUS "    Host:"             ${CMAKE_HOST_SYSTEM_NAME} ${CMAKE_HOST_SYSTEM_VERSION} ${CMAKE_HOST_SYSTEM_PROCESSOR})
if(CMAKE_CROSSCOMPILING)
  MESSAGE (STATUS "    Target:"         ${CMAKE_SYSTEM_NAME} ${CMAKE_SYSTEM_VERSION} ${CMAKE_SYSTEM_PROCESSOR})
endif()
MESSAGE (STATUS "    CMake:"            ${CMAKE_VERSION})
MESSAGE (STATUS "    CMake generator:"  ${CMAKE_GENERATOR})
MESSAGE (STATUS "    CMake build tool:" ${CMAKE_BUILD_TOOL})
if(MSVC)
  MESSAGE (STATUS "    MSVC:"           ${MSVC_VERSION})
endif()
if(CMAKE_GENERATOR MATCHES Xcode)
  MESSAGE (STATUS "    Xcode:"          ${XCODE_VERSION})
endif()

get_property(_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT _multi_config AND NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type (Release, Debug, RelWithDebInfo)" FORCE)
endif()
if(NOT _multi_config)
  MESSAGE (STATUS "    Configuration:"  ${CMAKE_BUILD_TYPE})
endif()

# Install: the bundles go to ${CMAKE_INSTALL_PREFIX}/${PLUGIN_INSTALLDIR}, where PLUGIN_INSTALLDIR
# is openfx's OFX/Plugins (cmake/OpenFX.cmake): "cmake --install build --prefix /usr" installs
# into /usr/OFX/Plugins and "--prefix /Library" into /Library/OFX/Plugins.

# The SupportExt sources: the submodule, or another checkout (SupportExt's CI tests its pull
# requests with openfx-misc)
set(OFXMISC_SUPPORTEXT_DIR "${PROJECT_SOURCE_DIR}/SupportExt" CACHE PATH "The openfx-supportext sources (default: the SupportExt submodule)")
get_filename_component(OFXMISC_SUPPORTEXT_DIR "${OFXMISC_SUPPORTEXT_DIR}" ABSOLUTE BASE_DIR "${CMAKE_BINARY_DIR}")
if(NOT OFXMISC_SUPPORTEXT_DIR STREQUAL "${PROJECT_SOURCE_DIR}/SupportExt")
  message(STATUS "    SupportExt:        ${OFXMISC_SUPPORTEXT_DIR}")
endif()

# Check that submodule have been initialized and updated
if(NOT EXISTS ${PROJECT_SOURCE_DIR}/openfx/include OR NOT EXISTS ${PROJECT_SOURCE_DIR}/openfx/cmake/OpenFX.cmake
   OR NOT EXISTS ${OFXMISC_SUPPORTEXT_DIR}/ofxsMacros.h)
  message(FATAL_ERROR
    "\n submodule(s) are missing, please update your repository:\n"
    "  > git submodule update --init --recursive\n")
endif()

# ========================== options ==========================

option(BUILD_MISC "Build the Misc plugins (Misc.ofx.bundle)" ON)
option(BUILD_CIMG_PLUGINS "Build the CImg plugins (CImg.ofx.bundle)" ON)
option(BUILD_SHADERTOY "Build the Shadertoy plugin (Shadertoy.ofx.bundle, needs OpenGL)" ON)
# Debug-only bundles by default. The defaults
# follow CMAKE_BUILD_TYPE at the first configure; set BUILD_TESTING and BUILD_DEBUGPROXY
# explicitly when changing CMAKE_BUILD_TYPE in an existing build directory.
string(TOUPPER "${CMAKE_BUILD_TYPE}" _build_type)
if(_build_type STREQUAL "DEBUG")
  set(_debug_build ON)
else()
  set(_debug_build OFF)
endif()
option(BUILD_TESTING "Build the Test bundle (host tests, for developers) and the functional ctests" ${_debug_build})
option(MATCHGRADE_REQUIRE_NUMPY "BUILD_TESTING: fail when there is no Python 3 with NumPy, for MatchGrade's Pitie checks" OFF)
option(MATCHGRADE_REQUIRE_OCIO "BUILD_TESTING: fail when OpenColorIO, for MatchGrade's comparisons, is not found" OFF)
option(BUILD_DEBUGPROXY "Build the DebugProxy bundle (wraps the plugin given by OFX_DEBUGPROXY_BINARY)" ${_debug_build})
option(BUILD_TEMPLATES "Build the Templates bundle (the model plug-ins of Templates/, so that they keep compiling)" OFF)
option(USE_OSMESA "Shadertoy: CPU rendering with OSMesa (OSMESA_PATH) and LLVM (LLVM_PATH)" OFF)
set(OSMESA_PATH "/opt/osmesa" CACHE PATH "USE_OSMESA: OSMesa prefix (mangled OSMesa, libMangledOSMesa32)")
set(LLVM_PATH "/opt/llvm" CACHE PATH "USE_OSMESA: LLVM prefix (bin/llvm-config)")
set(OSMESA_LICENSES_DIR "" CACHE PATH "USE_OSMESA: license texts of OSMesa and LLVM, installed into Shadertoy.ofx.bundle/Contents/Resources/licenses")
option(OSMESA_PKGCONFIG_STATIC "USE_OSMESA: link the static OSMesa with the flags of pkg-config --static (osmesa.pc's Libs.private)" OFF)
option(OFXMISC_GPU_CUDA "The plug-ins that render on the GPU also render with CUDA (needs clang 18 or later with the NVPTX target; not on macOS)" OFF)
if(OFXMISC_GPU_CUDA AND APPLE)
  message(FATAL_ERROR "OFXMISC_GPU_CUDA: macOS has no CUDA (the GPU renders use Metal there)")
endif()
option(OFX_BUILD_HOSTDEMO "Build openfx's hostDemo test host and install it into <prefix>/bin (CI render tests)" OFF)

# C++ standard: openfx's OFX_CXX_STANDARD (cmake/OpenFX.cmake), 17 by default (Natron RB-2.6,
# Qt5), or 20 (Qt6, RB-2.7): -DOFX_CXX_STANDARD=20. It is used by add_ofx_plugin and
# openfx::Support, without compiler extensions (-std=c++17, not -std=gnu++17).

# ========================== compiler flags ==========================
# Release: CMake's default flags (-O3 -DNDEBUG with GCC and Clang). For -O2: -DOFX_OPTFLAG=-O2 (openfx: appended to the plug-ins and
# openfx::Support), or -DCMAKE_CXX_FLAGS_RELEASE="-O2 -DNDEBUG" (all targets). Debug: -g, plus DEBUG (add_ofx_plugin) and -Wall -Wextra.
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang|Intel")
  add_compile_options($<$<CONFIG:Debug>:-Wall> $<$<CONFIG:Debug>:-Wextra>)
endif()
# openfx::Api adds the MinGW definitions (_USE_MATH_DEFINES,
# __USE_MINGW_ANSI_STDIO=1) and MSVC's /Zc:__cplusplus.
if(MSVC)
  ADD_COMPILE_OPTIONS(/MP)
  add_compile_definitions(NOMINMAX)
  # If the build system is at least Windows Vista (6.0), compile for Windows Vista. (The CImg
  # plug-ins no longer need it to be interruptible: their abort test uses openfx's
  # OFX::MultiThread::ThreadScope, a thread_local on Windows, see CImgFilter.h.)
  IF (NOT ${CMAKE_SYSTEM_VERSION} VERSION_LESS 6.0) # Windows Vista
    add_compile_definitions(_WIN32_WINNT=0x0600 WINVER=0x0600)
  ENDIF ()
endif()

# ========================== openfx ==========================
# openfx::Support (the C++ Support library, static), openfx::HostSupport (hostDemo),
# add_ofx_plugin and ARCHDIR (cmake/OpenFX.cmake). The OFX_EXTENSIONS_* (NATRON, NUKE,
# VEGAS, TUTTLE) and OFX_SUPPORTS_OPENGLRENDER options of openfx are ON by default, and are usage
# requirements of these targets.
# EXCLUDE_FROM_ALL: only what the bundles link is built, and openfx is not installed.
# HostSupport is only needed by hostDemo (OFX_BUILD_HOSTDEMO, openfx's BUILD_EXAMPLE_HOSTS), by
# openfx's ofxh Python module (OFX_PYTHON_BINDINGS, for tests/nuke/test_sampler.py) and by
# openfx's HostSupport GPU libraries (OFX_HOSTSUPPORT_OPENGL, _OPENCL, _METAL and _CUDA, the list
# for which openfx's CMakeLists.txt turns it on, which this normal variable would hide otherwise),
# and it needs the system expat (find_package(EXPAT)); DebugProxy compiles the two HostSupport
# sources it uses. These are openfx options (CMP0077: option() uses these variables).
if(OFX_BUILD_HOSTDEMO OR OFX_PYTHON_BINDINGS OR OFX_HOSTSUPPORT_OPENGL OR OFX_HOSTSUPPORT_OPENCL
   OR OFX_HOSTSUPPORT_METAL OR OFX_HOSTSUPPORT_CUDA)
  set(OFX_BUILD_HOSTSUPPORT ON)
else()
  set(OFX_BUILD_HOSTSUPPORT OFF)
endif()
set(BUILD_EXAMPLE_HOSTS ${OFX_BUILD_HOSTDEMO})
add_subdirectory(openfx EXCLUDE_FROM_ALL)
if(OFX_BUILD_HOSTDEMO AND NOT TARGET hostDemo)
  # openfx skips the example hosts with OFX_SUPPORTS_MULTITHREAD (hostDemo doesn't implement
  # the multi-thread suite)
  message(FATAL_ERROR "OFX_BUILD_HOSTDEMO=ON: openfx did not define the hostDemo target "
    "(hostDemo does not support OFX_SUPPORTS_MULTITHREAD=ON): set OFX_SUPPORTS_MULTITHREAD=OFF "
    "or OFX_BUILD_HOSTDEMO=OFF")
elseif(OFX_BUILD_HOSTDEMO)
  # hostDemo is built with the same OFX_EXTENSIONS_* as the plug-ins (so it renders the two
  # views of a stereo frame), and is installed next to the bundles' OFX directory
  add_custom_target(ofxmisc_hostdemo ALL)
  add_dependencies(ofxmisc_hostdemo hostDemo)
  # openfx's install rules are not used (EXCLUDE_FROM_ALL, and openfx's OFX_INSTALL is OFF).
  # Component hostDemo (each bundle is the component named after its target, e.g. Misc), so
  # that "cmake --install --component" can install it with the bundles (release.yml).
  install(PROGRAMS $<TARGET_FILE:hostDemo> DESTINATION bin COMPONENT hostDemo)
endif()
if(OFX_PYTHON_BINDINGS)
  # openfx is EXCLUDE_FROM_ALL: the ofxh module is built with the bundles only through a target
  # of ALL that depends on it, as hostDemo is
  add_custom_target(ofxmisc_ofxh ALL)
  add_dependencies(ofxmisc_ofxh ofxh)
endif()
# add_ofx_plugin, ofx_plugin_resources, ofx_target_openmp, ofx_deploy_bundle and ARCHDIR
# come from openfx/cmake/OpenFX.cmake (included by openfx's CMakeLists.txt).
message(STATUS "    OFX architecture:  ${ARCHDIR}")
message(STATUS "    Install directory: ${CMAKE_INSTALL_PREFIX}/${PLUGIN_INSTALLDIR}")

# Linux: link libGL (-lGL), not GLVND's libOpenGL and libGLX
if(NOT DEFINED OpenGL_GL_PREFERENCE)
  set(OpenGL_GL_PREFERENCE LEGACY)
endif()
find_package(OpenGL REQUIRED)

# The Windows SDK has GL/gl.h (OpenGL 1.1) but no GL/glext.h (MinGW-w64 and the Linux/Mesa
# GL headers have one): MSVC builds use the copy bundled in GL/ (Khronos glext.h, no
# KHR/khrplatform.h needed), for ColorLookup (Misc), Shadertoy and TestOpenGL (Test).
if(MSVC)
  set(OFXMISC_GLEXT_INCLUDE_DIR ${PROJECT_SOURCE_DIR})
endif()

# Include directory of openfx's Support plug-in helpers (ofxsProcessing.H...); SupportExt's comes
# with supportext_add_sources, Misc's is on the Misc target
INCLUDE_DIRECTORIES(${CMAKE_CURRENT_SOURCE_DIR}/openfx/Support/Plugins/include)

# supportext_add_sources(): the SupportExt sources of each bundle, compiled with its flags
include(${OFXMISC_SUPPORTEXT_DIR}/cmake/SupportExt.cmake)

# pocketfft's licence (BSD-3-Clause asks for its notice in binary distributions), copied for the
# Resources of the bundles that use pocketfft as Licence_pocketfft.txt (package-release.sh); call
# it after supportext_pocketfft(), which sets SUPPORTEXT_POCKETFFT_LICENCE
function(ofxmisc_pocketfft_licence out_var)
  get_property(_licence GLOBAL PROPERTY SUPPORTEXT_POCKETFFT_LICENCE)
  set(_dst "${CMAKE_CURRENT_BINARY_DIR}/generated/Licence_pocketfft.txt")
  configure_file("${_licence}" "${_dst}" COPYONLY)
  set(${out_var} "${_dst}" PARENT_SCOPE)
endfunction()

########################################################################
# The plug-in bundles: openfx's ofx_plugin_bundle_group(), with the table cmake/OFXMiscPlugins.cmake
########################################################################
# OFX_PLUGIN_BUNDLES (openfx's option) chooses, for each group (Misc, CImg, Shadertoy):
# - COMBINED (default): Misc.ofx.bundle, CImg.ofx.bundle and Shadertoy.ofx.bundle;
# - SEPARATE: one bundle per plug-in directory, named after its OFX identifier
#   (net.sf.openfx.Invert.ofx.bundle, net.sf.cimg.CImgBlur.ofx.bundle, ...; see the table), with
#   a generated Info.plist, and the icons and PyPlugs of that directory only. Its target and
#   install component are the table's short name (Invert, CImgBlur, ...).
# SEPARATE replaces the combined bundles (except Misc.ofx.bundle with TestRender alone in Debug
# builds): the two sets register the same identifiers, and a host must not load both.
include(cmake/OFXMiscPlugins.cmake)

########################################################################
# Misc.ofx.bundle
########################################################################
# OFXMISC_STANDALONE_BUNDLES: with OFX_PLUGIN_BUNDLES=COMBINED, these Misc plug-ins also get their
# own bundle (ALSO_SEPARATE), for the binary releases (release.yml: DenoiseSharpen and NoOp).
# Their plug-ins are also in Misc.ofx.bundle, with the same identifiers and versions: a host must
# not load both (install one or the other).
set(OFXMISC_STANDALONE_BUNDLES "" CACHE STRING
  "Misc plug-ins (names of cmake/OFXMiscPlugins.cmake) also built as their own bundle, e.g. DenoiseSharpen")
if(BUILD_MISC)
  foreach(_name IN LISTS OFXMISC_STANDALONE_BUNDLES)
    if(NOT _name IN_LIST OFXMISC_MISC_NAMES)
      message(FATAL_ERROR "OFXMISC_STANDALONE_BUNDLES: ${_name} is not a Misc plug-in of cmake/OFXMiscPlugins.cmake")
    endif()
  endforeach()
  # Test/TestRender.cpp (#ifdef DEBUG) is also in Misc.ofx.bundle in Debug
  # builds (it compiles to nothing in the others); its own bundle is Test.ofx.bundle
  set(_testrender)
  if(_debug_build)
    set(_testrender PLUGIN TestRender SOURCES Test/TestRender.cpp COMBINED_ONLY
      PROPERTIES OFXMISC_SUPPORTEXT_COMPONENTS THREADS)
  endif()
  # NO_DEPLOY: the pocketfft licence is added below, before ofx_deploy_bundle
  ofx_plugin_bundle_group(Misc
    COMBINED_INFO_PLIST Misc/Info.plist
    ALSO_SEPARATE ${OFXMISC_STANDALONE_BUNDLES}
    NO_DEPLOY
    COMMON_INCLUDE_DIRECTORIES ${PROJECT_SOURCE_DIR}/Misc ${OFXMISC_GLEXT_INCLUDE_DIR} # randomGenerator.H...
    OUT_TARGETS _misc_targets
    ${OFXMISC_MISC_PLUGINS} ${_testrender})
  # TRANSFORM3X3, compiled once for Misc and Test (SupportExt's supportext_object_library()), where Misc
  # compiles it: not with OFX_PLUGIN_BUNDLES=SEPARATE, where Misc is absent, or holds only TestRender (Debug)
  if(TARGET Misc)
    get_target_property(_misc_components Misc OFXMISC_SUPPORTEXT_COMPONENTS)
    if("TRANSFORM3X3" IN_LIST _misc_components)
      supportext_object_library(OFXMiscTransform3x3 LIKE Misc COMPONENTS TRANSFORM3X3)
    endif()
  endif()
  foreach(_t IN LISTS _misc_targets)
    # openfx::Support and OpenGL::GL come with supportext_add_sources
    get_target_property(_components ${_t} OFXMISC_SUPPORTEXT_COMPONENTS)
    if(NOT _components) # ContactSheet uses no SupportExt source
      set(_components)
    endif()
    get_target_property(_openmp ${_t} OFXMISC_OPENMP)
    if(_openmp) # DenoiseSharpen: OFX::ofxsPinOpenMPRuntime()
      list(APPEND _components OPENMP)
    endif()
    set(_objects)
    if(_t STREQUAL "Misc" AND TARGET OFXMiscTransform3x3)
      set(_objects OBJECTS OFXMiscTransform3x3)
    endif()
    supportext_add_sources(${_t} ${_objects} COMPONENTS ${_components})
    ofxmisc_gpu_kernels(${_t})
    get_target_property(_pocketfft ${_t} OFXMISC_POCKETFFT)
    if(_pocketfft) # MatchGrade's alignment: pocketfft_hdronly.h, single-threaded (its calls are)
      supportext_pocketfft(${_t} NO_MULTITHREADING)
    endif()
    # the licence, for those and for the SupportExt components that use pocketfft (GRAINFIT: Grain)
    get_property(_uses_pocketfft TARGET ${_t} PROPERTY SUPPORTEXT_POCKETFFT_THREADS SET)
    if(_uses_pocketfft)
      ofxmisc_pocketfft_licence(_misc_fft_licence)
      ofx_plugin_resources(${_t} "${_misc_fft_licence}")
    endif()
    ofx_deploy_bundle(${_t})
  endforeach()
endif(BUILD_MISC)

########################################################################
# Shadertoy.ofx.bundle
########################################################################
if(BUILD_SHADERTOY)
  # one plug-in: the target is Shadertoy in both modes (Shadertoy.ofx.bundle, or
  # net.sf.openfx.Shadertoy.ofx.bundle with OFX_PLUGIN_BUNDLES=SEPARATE); NO_DEPLOY: the OSMesa
  # licences are added below, before ofx_deploy_bundle
  # every Shadertoy/*.cpp (Shadertoy, ShadertoyParse, ShadertoyRenderGL, ShadertoyRenderMesa)
  file(GLOB _shadertoy_sources "${PROJECT_SOURCE_DIR}/Shadertoy/*.cpp")
  ofx_plugin_bundle_group(Shadertoy COMBINED_INFO_PLIST Shadertoy/Info.plist NO_DEPLOY
    PLUGIN Shadertoy ID net.sf.openfx.Shadertoy
      SOURCES ${_shadertoy_sources}
      RESOURCES Shadertoy/net.sf.openfx.Shadertoy.png Shadertoy/net.sf.openfx.Shadertoy.svg
                Shadertoy/presets) # with its contents
  # OGL_RENDER: the contexts of the OpenGL renders, and glad
  supportext_add_sources(Shadertoy COMPONENTS THREADS OGL_RENDER)
  target_link_libraries(Shadertoy PRIVATE OpenGL::GL)
  if(USE_OSMESA)
    # -DHAVE_OSMESA, OSMesa's headers for ShadertoyRenderMesa.cpp
    # only, and -L$(OSMESA_PATH)/lib -lMangledOSMesa32 -lz `llvm-config ...`.
    # Natron's build-plugins.sh may instead give OSMESA_INCLUDES and OSMESA_LIBRARIES (all the
    # link flags, LLVM included).
    target_compile_definitions(Shadertoy PRIVATE HAVE_OSMESA)
    # The OSMesa (and LLVM) link flags go in the imported target OSMesa::OSMesa (SupportExt's
    # convention); its include directories are only used by ShadertoyRenderMesa.cpp.
    if(MSVC)
      # MSVC: osmesa-install's MSVC archives (windows-msvc-mt-x86_64, /MT, and
      # windows-msvc-md-x86_64, /MD) have no osmesa.pc and no llvm-config flags for cl, but a
      # CMake config, OSMESA_PATH/lib/cmake/OSMesa (or CMAKE_PREFIX_PATH, OSMesa_DIR): the
      # imported targets OSMesa::OSMesa (OSMesa and the LLVM libraries it needs; OSMesa::GLU is
      # not used) and the CRT it was built with, OSMesa_MSVC_RUNTIME_LIBRARY, which every object
      # of Shadertoy must use (openfx's Support library included: CMAKE_MSVC_RUNTIME_LIBRARY).
      find_package(OSMesa CONFIG REQUIRED HINTS "${OSMESA_PATH}")
      get_target_property(_shadertoy_crt Shadertoy MSVC_RUNTIME_LIBRARY)
      if(NOT _shadertoy_crt)
        set(_shadertoy_crt "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL") # CMake's default
      endif()
      if(NOT _shadertoy_crt STREQUAL "${OSMesa_MSVC_RUNTIME_LIBRARY}")
        message(FATAL_ERROR "USE_OSMESA: the OSMesa of ${OSMesa_DIR} is built with the CRT ${OSMesa_MSVC_RUNTIME_LIBRARY}, Shadertoy with ${_shadertoy_crt}: configure with -DCMAKE_MSVC_RUNTIME_LIBRARY=${OSMesa_MSVC_RUNTIME_LIBRARY} (also for Debug builds), or use the osmesa-install archive of that CRT (windows-msvc-mt: MultiThreaded, windows-msvc-md: MultiThreadedDLL)")
      endif()
      get_target_property(_osmesa_includes OSMesa::OSMesa INTERFACE_INCLUDE_DIRECTORIES)
      if(NOT EXISTS "${_osmesa_includes}/GL/osmesa.h")
        message(FATAL_ERROR "USE_OSMESA: ${_osmesa_includes}/GL/osmesa.h not found (OSMesa of ${OSMesa_DIR})")
      endif()
      message(STATUS "Shadertoy: OSMesa of ${OSMesa_DIR} (CRT ${OSMesa_MSVC_RUNTIME_LIBRARY})")
    elseif(DEFINED OSMESA_LIBRARIES)
      if(NOT DEFINED OSMESA_INCLUDES)
        set(OSMESA_INCLUDES "${OSMESA_PATH}/include")
      endif()
      separate_arguments(_osmesa_libs UNIX_COMMAND "${OSMESA_LIBRARIES}")
      set(_osmesa_includes ${OSMESA_INCLUDES})
    else()
      find_package(PkgConfig)
      if(PKG_CONFIG_FOUND)
        # only OSMESA_PATH's osmesa.pc, not the system's (PKG_CONFIG_LIBDIR replaces the default path)
        set(_pkg_config_path "$ENV{PKG_CONFIG_PATH}")
        set(_pkg_config_libdir "$ENV{PKG_CONFIG_LIBDIR}")
        set(ENV{PKG_CONFIG_PATH} "")
        if(WIN32) # MSYS2's pkgconf is a native program: ';' separator (the paths have drive letters)
          set(ENV{PKG_CONFIG_LIBDIR} "${OSMESA_PATH}/lib/pkgconfig;${OSMESA_PATH}/lib64/pkgconfig")
        else()
          set(ENV{PKG_CONFIG_LIBDIR} "${OSMESA_PATH}/lib/pkgconfig:${OSMESA_PATH}/lib64/pkgconfig")
        endif()
        pkg_check_modules(PC_OSMESA IMPORTED_TARGET osmesa) # not OSMESA_: OSMESA_LIBRARIES is an input
        set(ENV{PKG_CONFIG_PATH} "${_pkg_config_path}")
        set(ENV{PKG_CONFIG_LIBDIR} "${_pkg_config_libdir}")
      endif()
      if(TARGET PkgConfig::PC_OSMESA)
        get_target_property(_osmesa_includes PkgConfig::PC_OSMESA INTERFACE_INCLUDE_DIRECTORIES)
        get_target_property(_osmesa_libs PkgConfig::PC_OSMESA INTERFACE_LINK_LIBRARIES)
        get_target_property(_osmesa_opts PkgConfig::PC_OSMESA INTERFACE_LINK_OPTIONS)
        if(_osmesa_opts)
          list(PREPEND _osmesa_libs ${_osmesa_opts})
        endif()
        if(OSMESA_PKGCONFIG_STATIC)
          # the static library (osmesa-install's default): also its Libs.private (pkg-config
          # --static), e.g. -lsynchronization -lws2_32 on Windows. Only with OSMESA_PKGCONFIG_STATIC
          # (release.yml): a Natron SDK's osmesa.pc may have build-machine paths there.
          if(NOT EXISTS "${OSMESA_PATH}/lib/libMangledOSMesa32.a")
            message(FATAL_ERROR "OSMESA_PKGCONFIG_STATIC: ${OSMESA_PATH}/lib/libMangledOSMesa32.a not found (a static OSMesa is needed)")
          endif()
          if(NOT PC_OSMESA_STATIC_LDFLAGS)
            message(FATAL_ERROR "OSMESA_PKGCONFIG_STATIC: pkg-config --static gave no link flags for ${OSMESA_PATH}'s osmesa.pc")
          endif()
          set(_osmesa_libs ${PC_OSMESA_STATIC_LDFLAGS})
        endif()
      elseif(OSMESA_PKGCONFIG_STATIC)
        message(FATAL_ERROR "OSMESA_PKGCONFIG_STATIC: pkg-config (${PKG_CONFIG_EXECUTABLE}) or a usable osmesa.pc in ${OSMESA_PATH}/lib/pkgconfig was not found (only that prefix is searched, so its Requires must be there too)")
      else()
        message(STATUS "osmesa.pc not found or unusable in ${OSMESA_PATH} (only that prefix is searched, so its Requires must be there too): using ${OSMESA_PATH}/include and -lMangledOSMesa32")
        set(_osmesa_includes "${OSMESA_PATH}/include")
        set(_osmesa_libs "-L${OSMESA_PATH}/lib" -lMangledOSMesa32)
      endif()
      if(NOT EXISTS "${_osmesa_includes}/GL/osmesa.h")
        message(FATAL_ERROR "USE_OSMESA: ${_osmesa_includes}/GL/osmesa.h not found (set OSMESA_PATH)")
      endif()
      # LLVM
      set(_llvm_config "${LLVM_PATH}/bin/llvm-config")
      if(WIN32 AND NOT EXISTS "${_llvm_config}" AND EXISTS "${_llvm_config}.exe")
        set(_llvm_config "${_llvm_config}.exe")
      endif()
      if(NOT EXISTS "${_llvm_config}")
        message(FATAL_ERROR "USE_OSMESA: ${_llvm_config} not found (set LLVM_PATH)")
      endif()
      execute_process(COMMAND "${_llvm_config}" --version OUTPUT_VARIABLE _llvm_version
                      OUTPUT_STRIP_TRAILING_WHITESPACE)
      if(_llvm_version VERSION_GREATER_EQUAL 15)
        # Recent Mesa (e.g. 25.0) needs LLVM >= 15 and more LLVM components.
        # --link-static: also link LLVM statically if it was built in shared mode (Homebrew, MacPorts).
        set(_llvm_config_flags --link-static --ldflags --libs bitwriter engine mcdisassembler mcjit core
            executionengine scalaropts transformutils instcombine coroutines native passes --system-libs)
      else()
        set(_llvm_config_flags --ldflags --libs engine mcjit mcdisassembler --system-libs)
      endif()
      execute_process(COMMAND "${_llvm_config}" ${_llvm_config_flags} OUTPUT_VARIABLE _llvm_libs
                      RESULT_VARIABLE _r OUTPUT_STRIP_TRAILING_WHITESPACE)
      if(NOT _r EQUAL 0)
        message(FATAL_ERROR "USE_OSMESA: ${_llvm_config} ${_llvm_config_flags} failed")
      endif()
      string(REPLACE "\n" " " _llvm_libs "${_llvm_libs}")
      separate_arguments(_llvm_libs UNIX_COMMAND "${_llvm_libs}")
      list(APPEND _osmesa_libs -lz ${_llvm_libs})
      message(STATUS "Shadertoy: OSMesa in ${OSMESA_PATH}, LLVM ${_llvm_version} in ${LLVM_PATH}")
    endif()
    if(NOT MSVC)
      add_library(OSMesa::OSMesa INTERFACE IMPORTED)
      set_target_properties(OSMesa::OSMesa PROPERTIES INTERFACE_LINK_LIBRARIES "${_osmesa_libs}")
    endif()
    # The Gallium drivers of the linked OSMesa, the options of the CPU Driver menu: OSMesa is linked
    # statically, so the drivers it has now are the ones Shadertoy renders with. Each driver is a
    # link test (nothing runs: cross-compiling works) of its screen-creation function, which
    # Gallium's sw_screen_create_named() calls: softpipe_create_screen, llvmpipe_create_screen and
    # swr_create_screen (OpenSWR, removed in Mesa 22.0, see its docs/relnotes/22.0.0.rst). The tests
    # run at every configure (a few seconds), so a new OSMesa in the same prefix is seen. If OSMesa
    # doesn't link in a test program at all (a warning), or has neither softpipe nor llvmpipe (a
    # shared OSMesa doesn't export them; swr never comes without them), the drivers can't be told:
    # softpipe and llvmpipe, the drivers of every osmesa-install build since Mesa 22.
    include(CheckCXXSourceCompiles)
    set(_saved_vars CMAKE_REQUIRED_LIBRARIES CMAKE_REQUIRED_QUIET CMAKE_TRY_COMPILE_TARGET_TYPE
        CMAKE_TRY_COMPILE_CONFIGURATION)
    foreach(_v ${_saved_vars})
      set(_saved_${_v} "${${_v}}")
    endforeach()
    set(CMAKE_REQUIRED_LIBRARIES OSMesa::OSMesa)
    set(CMAKE_REQUIRED_QUIET ON)
    set(CMAKE_TRY_COMPILE_TARGET_TYPE EXECUTABLE) # a link test, even if a toolchain file says STATIC_LIBRARY
    # a configuration of the imported OSMesa::OSMesa with multi-config generators (Visual Studio)
    if(CMAKE_BUILD_TYPE)
      set(CMAKE_TRY_COMPILE_CONFIGURATION "${CMAKE_BUILD_TYPE}")
    else()
      set(CMAKE_TRY_COMPILE_CONFIGURATION Release)
    endif()
    unset(SHADERTOY_OSMESA_LINKS CACHE)
    check_cxx_source_compiles("extern \"C\" void* OSMesaCreateContextAttribs(const int*, void*);
int main() { return OSMesaCreateContextAttribs(0, 0) != 0; }" SHADERTOY_OSMESA_LINKS)
    set(_osmesa_drivers)
    if(SHADERTOY_OSMESA_LINKS)
      foreach(_driver softpipe llvmpipe swr)
        unset(SHADERTOY_OSMESA_HAS_${_driver} CACHE)
        check_cxx_source_compiles("extern \"C\" void* ${_driver}_create_screen(void*);
int main() { return ${_driver}_create_screen(0) != 0; }" SHADERTOY_OSMESA_HAS_${_driver})
        if(SHADERTOY_OSMESA_HAS_${_driver})
          list(APPEND _osmesa_drivers ${_driver})
        endif()
      endforeach()
    endif()
    foreach(_v ${_saved_vars})
      if("${_saved_${_v}}" STREQUAL "")
        unset(${_v})
      else()
        set(${_v} "${_saved_${_v}}")
      endif()
    endforeach()
    if(NOT SHADERTOY_OSMESA_LINKS)
      message(WARNING "Shadertoy: OSMesa doesn't link in a test program (see the configure log), so its Gallium drivers can't be told: the CPU Driver menu has softpipe and llvmpipe")
      set(_osmesa_drivers softpipe llvmpipe)
    elseif(NOT _osmesa_drivers MATCHES "softpipe|llvmpipe")
      message(STATUS "Shadertoy: OSMesa has no softpipe or llvmpipe symbol (a shared OSMesa?): assuming softpipe and llvmpipe")
      set(_osmesa_drivers softpipe llvmpipe)
    else()
      message(STATUS "Shadertoy: OSMesa's Gallium drivers: ${_osmesa_drivers}")
    endif()
    foreach(_driver ${_osmesa_drivers})
      string(TOUPPER "${_driver}" _driver)
      target_compile_definitions(Shadertoy PRIVATE OFX_OSMESA_HAS_${_driver})
    endforeach()
    set_property(SOURCE Shadertoy/ShadertoyRenderMesa.cpp APPEND PROPERTY INCLUDE_DIRECTORIES ${_osmesa_includes})
    # Shadertoy links OSMesa::OSMesa without its usage requirements (LINK_ONLY): the include
    # directories of the MSVC config's (Mesa's GL/gl.h) and its USE_MGL_NAMESPACE are only for
    # ShadertoyRenderMesa.cpp (above; it includes GL/gl_mangle.h), since ShadertoyRenderGL.cpp
    # uses the system's OpenGL
    add_library(ofxmisc_osmesa INTERFACE)
    target_link_libraries(ofxmisc_osmesa INTERFACE "$<LINK_ONLY:OSMesa::OSMesa>")
    target_link_libraries(Shadertoy PRIVATE ofxmisc_osmesa)
  endif()
  if(USE_OSMESA AND OSMESA_LICENSES_DIR)
    # the licenses of the statically linked OSMesa and LLVM (before ofx_deploy_bundle, which signs)
    file(GLOB _osmesa_licenses LIST_DIRECTORIES true "${OSMESA_LICENSES_DIR}/*")
    if(NOT _osmesa_licenses)
      message(FATAL_ERROR "OSMESA_LICENSES_DIR: no file in ${OSMESA_LICENSES_DIR}")
    endif()
    ofx_plugin_resources(Shadertoy DESTINATION licenses ${_osmesa_licenses})
  endif()
  ofx_deploy_bundle(Shadertoy)
endif()

########################################################################
# Licence (OFX_LICENSE): GPL (default), or COMMERCIAL (Natron's NATRON_LICENSE), which leaves out
# the GPL-only code: FFTW in the CImg plug-ins (below)
########################################################################
set(OFX_LICENSE "GPL" CACHE STRING "GPL, or COMMERCIAL (no FFTW)")
set_property(CACHE OFX_LICENSE PROPERTY STRINGS GPL COMMERCIAL)
if(NOT OFX_LICENSE MATCHES "^(GPL|COMMERCIAL)$")
  message(FATAL_ERROR "OFX_LICENSE must be GPL or COMMERCIAL, not \"${OFX_LICENSE}\"")
endif()

########################################################################
# CImg.ofx.bundle
########################################################################
if(BUILD_CIMG_PLUGINS)
# Licence and FFT backend of the CImg plug-ins (OFX_LICENSE and FFT), with the same
# names, values and rules as openfx-gmic's CMakeLists.txt (OFX_LICENSE and FFT), plus FFT=pow2,
# except that pocketfft is the default for all licences (no dependency, no global FFTW planner
# shared with other plug-ins, and faster than FFTW in our benchmarks).
# OFX_LICENSE: GPL (default), or COMMERCIAL (Natron's NATRON_LICENSE), which does not use FFTW (GPL).
# FFT: the library of the Fourier transforms of ConvolveCImg, DefocusCImg, ZDefocusCImg and the fft() of
# ExpressionCImg (CImgFFTConvolve.h):
# fftw3 (FFTW, GPL, multithreaded, opt-in), pocketfft (BSD-3-Clause, header-only, downloaded at
# SupportExt's pin by supportext_pocketfft(), through CImg's cimg_use_pocketfft, CImg >= 4.0.8), or pow2 (CImg's own FFT,
# which only handles power-of-two sizes: the images are padded to the next power of two). Empty
# (default): pocketfft. COMMERCIAL builds can't use FFTW.
set(FFT "" CACHE STRING "FFT of the CImg plug-ins: pocketfft (empty: the default), pow2, or fftw3 (GPL only)")
set_property(CACHE FFT PROPERTY STRINGS "" pocketfft pow2 fftw3)
if(FFT)
  set(CIMG_FFT "${FFT}")
else()
  set(CIMG_FFT pocketfft)
endif()
if(NOT CIMG_FFT MATCHES "^(fftw3|pocketfft|pow2)$")
  message(FATAL_ERROR "FFT must be fftw3, pocketfft or pow2, not \"${CIMG_FFT}\"")
endif()
if(OFX_LICENSE STREQUAL "COMMERCIAL" AND CIMG_FFT STREQUAL "fftw3")
  message(FATAL_ERROR "OFX_LICENSE=COMMERCIAL needs FFT=pocketfft or pow2, not \"${CIMG_FFT}\" (FFTW is GPL)")
endif()

# CImg/CImg.h (downloaded and patched) and CImg/Inpaint/inpaint.h
include(cmake/OFXMiscCImg.cmake)

set(_cimg_fft_licence)
# The settings of every CImg bundle: _cimg_defs, _cimg_libs and _cimg_incs (the group's COMMON_*)
set(_cimg_defs)
set(_cimg_libs)
set(_cimg_incs ${CIMG_DIR})
# The FFT library (FFT): defined for all the sources of the bundle, since they
# share CImg's inline code.
if(CIMG_FFT STREQUAL "fftw3")
  # FFTW, multithreaded (fftw3_threads), as openfx-gmic: CImg only uses its double precision library
  # (libfftw3), and creates its plans under its own lock. Linked with -l flags (pkg-config's
  # LDFLAGS), not full paths, so that -static (MinGW) links the static libraries.
  find_package(PkgConfig)
  # FFTW >= 3.3.5: fftw_make_planner_thread_safe() (cimgFFTLoad(), CImg/CImgFFTConvolve.h), as
  # openfx-gmic (NatronGitHub/openfx-gmic#93)
  if(PKG_CONFIG_FOUND)
    pkg_check_modules(FFTW3 "fftw3>=3.3.5")
    if(NOT FFTW3_FOUND)
      pkg_check_modules(_FFTW3_ANY QUIET fftw3)
      if(_FFTW3_ANY_FOUND)
        message(FATAL_ERROR "FFTW ${_FFTW3_ANY_VERSION} is too old: FFT=fftw3 needs FFTW >= 3.3.5 "
          "(fftw_make_planner_thread_safe), or use the default FFT=pocketfft")
      endif()
    endif()
  endif()
  if(FFTW3_FOUND)
    pkg_get_variable(_fftw3_libdir fftw3 libdir)
    find_library(FFTW3_THREADS_LIBRARY fftw3_threads HINTS ${_fftw3_libdir} ${FFTW3_LIBRARY_DIRS})
    if(NOT FFTW3_THREADS_LIBRARY)
      message(FATAL_ERROR "fftw3_threads not found (in ${_fftw3_libdir})")
    endif()
    list(APPEND _cimg_incs ${FFTW3_INCLUDE_DIRS})
    # pkg-config --libs fftw3, with fftw3_threads first (it uses fftw3)
    set(_fftw3_libs ${FFTW3_LDFLAGS})
    list(FILTER _fftw3_libs EXCLUDE REGEX "^-l")
    list(APPEND _cimg_libs ${_fftw3_libs} -lfftw3_threads ${FFTW3_LIBRARIES})
  else()
    # no pkg-config (e.g. MSVC): FFTW's headers and libraries (fftw.org's Windows DLLs include the
    # threads in libfftw3-3)
    find_path(FFTW3_INCLUDE_DIR fftw3.h)
    find_library(FFTW3_LIBRARY NAMES fftw3 libfftw3-3)
    find_library(FFTW3_THREADS_LIBRARY NAMES fftw3_threads)
    if(NOT FFTW3_INCLUDE_DIR OR NOT FFTW3_LIBRARY)
      message(FATAL_ERROR "FFTW3 (FFT=fftw3) not found: install it "
        "(MacPorts: fftw-3, MSYS2: \${MINGW_PACKAGE_PREFIX}-fftw, Ubuntu: libfftw3-dev), or configure "
        "with -DFFT=pocketfft (or pow2)")
    endif()
    list(APPEND _cimg_incs ${FFTW3_INCLUDE_DIR})
    set(_fftw3_check_libs ${FFTW3_LIBRARY})
    if(FFTW3_THREADS_LIBRARY)
      list(PREPEND _fftw3_check_libs ${FFTW3_THREADS_LIBRARY})
    endif()
    # no version from pkg-config: check for fftw_make_planner_thread_safe() (FFTW >= 3.3.5)
    include(CheckCXXSourceCompiles)
    set(CMAKE_REQUIRED_INCLUDES ${FFTW3_INCLUDE_DIR})
    set(CMAKE_REQUIRED_LIBRARIES ${_fftw3_check_libs})
    check_cxx_source_compiles("#include <fftw3.h>
int main() { fftw_make_planner_thread_safe(); return 0; }" CIMG_FFTW3_HAS_PLANNER_THREAD_SAFE)
    unset(CMAKE_REQUIRED_INCLUDES)
    unset(CMAKE_REQUIRED_LIBRARIES)
    if(NOT CIMG_FFTW3_HAS_PLANNER_THREAD_SAFE)
      message(FATAL_ERROR "FFTW in ${FFTW3_INCLUDE_DIR} has no fftw_make_planner_thread_safe(): "
        "FFT=fftw3 needs FFTW >= 3.3.5 with its threads library, or use the default FFT=pocketfft")
    endif()
    list(APPEND _cimg_libs ${_fftw3_check_libs})
  endif()
  list(APPEND _cimg_defs cimg_use_fftw3)
elseif(CIMG_FFT STREQUAL "pocketfft")
  # pocketfft, header-only, from supportext_pocketfft() (below, for every CImg target)
  list(APPEND _cimg_defs cimg_use_pocketfft)
endif()
message(STATUS "CImg plug-ins: ${OFX_LICENSE}, FFT: ${CIMG_FFT}, CImg ${CIMGVERSION} patched as openfx-gmic ${CIMG_PATCHES_FROM}")
# MSVC is OpenMP 2.0 and has issues (https://github.com/dtschump/CImg/issues/208): the table's
# OPENMP is not passed with MSVC. NO_DEPLOY: the FFT licence is added below.
ofx_plugin_bundle_group(CImg
  COMBINED_INFO_PLIST CImg/Info.plist
  COMMON_COMPILE_DEFINITIONS ${_cimg_defs}
  COMMON_LINK_LIBRARIES ${_cimg_libs}
  COMMON_INCLUDE_DIRECTORIES ${_cimg_incs}
  NO_DEPLOY
  OUT_TARGETS _cimg_targets
  ${OFXMISC_CIMG_PLUGINS})
if(CIMG_FFT STREQUAL "pocketfft")
  # pocketfft_hdronly.h at SupportExt's pin, for every CImg target (they share CImg's inline code):
  # multithreaded (std::thread), except on Windows (MinGW and MSVC), single-threaded as in
  # openfx-gmic (NatronGitHub/openfx-gmic#94): its static thread pool is destroyed when the host
  # unloads the plug-in (FreeLibrary runs the DLL's static destructors under the loader lock), and
  # ~thread_pool() joins the worker threads, which wait for that lock in LdrShutdownThread
  # (deadlock). Offline builds: -DSUPPORTEXT_POCKETFFT=<path>, the unpatched header at the pin.
  if(WIN32)
    set(_pocketfft_threads NO_MULTITHREADING)
  else()
    set(_pocketfft_threads MULTITHREADING)
  endif()
  foreach(_t IN LISTS _cimg_targets)
    supportext_pocketfft(${_t} ${_pocketfft_threads})
  endforeach()
  ofxmisc_pocketfft_licence(_cimg_fft_licence)
endif()
foreach(_t IN LISTS _cimg_targets)
  get_target_property(_components ${_t} OFXMISC_SUPPORTEXT_COMPONENTS)
  get_target_property(_openmp ${_t} OFXMISC_OPENMP)
  if(_openmp) # every CImg plug-in: OFX::ofxsPinOpenMPRuntime() (CImgFilter.h)
    list(APPEND _components OPENMP)
  endif()
  supportext_add_sources(${_t} COMPONENTS ${_components}) # LUT: ChromaBlur, HistEQ
  ofxmisc_gpu_kernels(${_t})
  if(NOT MSVC AND TARGET OpenMP::OpenMP_CXX) # MSVC: no OpenMP (the table's OPENMP is not passed)
    target_compile_definitions(${_t} PRIVATE cimg_use_openmp)
  endif()
  get_target_property(_fft ${_t} OFXMISC_FFT)
  if(_fft AND _cimg_fft_licence) # the plug-ins that use CImg/CImgFFTConvolve.h
    ofx_plugin_resources(${_t} "${_cimg_fft_licence}")
  endif()
  ofx_deploy_bundle(${_t})
endforeach()
endif(BUILD_CIMG_PLUGINS)

########################################################################
# Test.ofx.bundle (BUILD_TESTING)
########################################################################
if(BUILD_TESTING)
  # every Test/*.cpp, so that a new test plug-in can't be left out of the bundle
  file(GLOB _test_sources "${PROJECT_SOURCE_DIR}/Test/*.cpp")
  add_ofx_plugin(Test INFO_PLIST Test/Info.plist SOURCES ${_test_sources})
  if(TARGET OFXMiscTransform3x3)
    supportext_add_sources(Test OBJECTS OFXMiscTransform3x3 COMPONENTS THREADS TRANSFORM3X3) # + SHUTTER
  else()
    supportext_add_sources(Test COMPONENTS THREADS TRANSFORM3X3) # + SHUTTER
  endif()
  target_link_libraries(Test PRIVATE OpenGL::GL ${CMAKE_DL_LIBS}) # dl: eglGetCurrentContext lookup (TestOpenGL)
  target_include_directories(Test PRIVATE ${OFXMISC_GLEXT_INCLUDE_DIR}) # MSVC: GL/glext.h
  ofx_deploy_bundle(Test)
endif()

########################################################################
# functional_infinite_limits (ctest, BUILD_TESTING): tests/formulas/functional/infinite_limits.cpp checks the
# per-pixel formulas of Merge 3, Rectangle and Radial, and Roto on infinite inputs, which a render can't give
# them (hostDemo reads only finite images). ctest --test-dir build -R functional_
########################################################################
if(BUILD_TESTING)
  enable_testing()
  add_executable(functional_infinite_limits tests/formulas/functional/infinite_limits.cpp)
  set_target_properties(functional_infinite_limits PROPERTIES CXX_STANDARD ${OFX_CXX_STANDARD} CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
  target_include_directories(functional_infinite_limits PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${OFXMISC_SUPPORTEXT_DIR})
  target_link_libraries(functional_infinite_limits PRIVATE openfx::Support)
  # the plug-ins' code generation (OFX_OPTFLAG, OFX_X86_64_V2), for the formulas it checks
  ofx_target_optflag(functional_infinite_limits)
  add_test(NAME functional_infinite_limits COMMAND functional_infinite_limits)
endif()

########################################################################
# functional_godrays_box_tiles (ctest, BUILD_TESTING): tests/godrays/functional/box_tiles.cpp checks GodRays' Box
# under a perspective that the host concatenates from upstream, which hostDemo can't attach: tiles rendered from the
# source fetched for their RoI equal the whole render, and affine transforms are unchanged. It runs GodRaysSample.h
# on the fake host of SupportExt's tests (SupportExt/tests/cmake/common/MockHost.h, SxCheck.h).
########################################################################
if(BUILD_TESTING)
  add_executable(functional_godrays_box_tiles tests/godrays/functional/box_tiles.cpp)
  set_target_properties(functional_godrays_box_tiles PROPERTIES CXX_STANDARD ${OFX_CXX_STANDARD} CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
  target_include_directories(functional_godrays_box_tiles PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${OFXMISC_SUPPORTEXT_DIR}
    ${OFXMISC_SUPPORTEXT_DIR}/tests/cmake/common ${PROJECT_SOURCE_DIR}/openfx/Support/Library)
  target_link_libraries(functional_godrays_box_tiles PRIVATE openfx::Support)
  ofx_target_optflag(functional_godrays_box_tiles)
  # the warnings of SupportExt's test programs (sx_test_warnings in SupportExt/tests/cmake/common/SxTest.cmake), as
  # errors: ctest shows the build output of a passing test only on failure
  if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(functional_godrays_box_tiles PRIVATE -Wall -Wextra -Wno-unused-parameter)
    set_target_properties(functional_godrays_box_tiles PROPERTIES COMPILE_WARNING_AS_ERROR ON)
  endif()
  add_test(NAME functional_godrays_box_tiles COMMAND functional_godrays_box_tiles)
endif()

########################################################################
# functional_godrays_gpu_kernels (ctest, BUILD_TESTING): tests/godrays/functional/gpu_kernels.cpp runs the GPU kernels
# of GodRays 2 (GodRays/GodRaysKernels.h), built as C++ (SupportExt's component GPU_REFERENCE), with the parameter
# blocks of the GPU render, against its CPU stages (GodRays/GodRaysPasses.h), on the fake host of SupportExt's tests.
########################################################################
if(BUILD_TESTING)
  add_executable(functional_godrays_gpu_kernels tests/godrays/functional/gpu_kernels.cpp)
  set_target_properties(functional_godrays_gpu_kernels PROPERTIES CXX_STANDARD ${OFX_CXX_STANDARD} CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
  supportext_add_sources(functional_godrays_gpu_kernels COMPONENTS THREADS GPU_REFERENCE)
  target_include_directories(functional_godrays_gpu_kernels PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/GodRays ${PROJECT_SOURCE_DIR}/Misc
    ${OFXMISC_SUPPORTEXT_DIR}/tests/cmake/common ${PROJECT_SOURCE_DIR}/openfx/Support/Library)
  ofx_target_optflag(functional_godrays_gpu_kernels)
  # its warnings as errors, as for functional_godrays_box_tiles
  if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(functional_godrays_gpu_kernels PRIVATE -Wall -Wextra -Wno-unused-parameter)
    set_target_properties(functional_godrays_gpu_kernels PROPERTIES COMPILE_WARNING_AS_ERROR ON)
  endif()
  add_test(NAME functional_godrays_gpu_kernels COMMAND functional_godrays_gpu_kernels)
endif()

########################################################################
# functional_shadertoy_render_queue (ctest, BUILD_TESTING): tests/shadertoy/functional/render_queue.cpp checks the order
# of the renders of a Shadertoy with feedback on the CPU (Shadertoy/ShadertoyRenderQueue.h), which changes only the speed.
########################################################################
if(BUILD_TESTING)
  find_package(Threads REQUIRED)
  add_executable(functional_shadertoy_render_queue tests/shadertoy/functional/render_queue.cpp)
  set_target_properties(functional_shadertoy_render_queue PROPERTIES CXX_STANDARD ${OFX_CXX_STANDARD} CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
  target_include_directories(functional_shadertoy_render_queue PRIVATE ${PROJECT_SOURCE_DIR}/Shadertoy)
  target_link_libraries(functional_shadertoy_render_queue PRIVATE Threads::Threads)
  # its warnings as errors, as for functional_godrays_box_tiles
  if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(functional_shadertoy_render_queue PRIVATE -Wall -Wextra)
    set_target_properties(functional_shadertoy_render_queue PROPERTIES COMPILE_WARNING_AS_ERROR ON)
  endif()
  add_test(NAME functional_shadertoy_render_queue COMMAND functional_shadertoy_render_queue)
  set_tests_properties(functional_shadertoy_render_queue PROPERTIES TIMEOUT 120) # under a second; more if a render hangs
endif()

# ofxmisc_overlay_host_test(TARGET TEST SOURCES...): a program that sends a plug-in of the build tree the actions of a
# viewer, on hostDemo's host classes (tests/common/OverlayHost.h), and its tests, TEST_drawsuite, TEST_natron and
# TEST_opengl: a host with a DrawSuite, Natron, and a host without a DrawSuite
function(ofxmisc_overlay_host_test target test)
  set(_hostdemo ${PROJECT_SOURCE_DIR}/openfx/HostSupport/examples)
  add_executable(${target} ${ARGN} ${_hostdemo}/hostDemoClipInstance.cpp ${_hostdemo}/hostDemoEffectInstance.cpp
    ${_hostdemo}/hostDemoHostDescriptor.cpp ${_hostdemo}/hostDemoParamInstance.cpp)
  target_include_directories(${target} PRIVATE ${_hostdemo} openfx/Support/include openfx/Support/Library)
  target_link_libraries(${target} PRIVATE OfxHost)
  ofx_host_stack(${target})
  foreach(_mode drawsuite natron opengl)
    add_test(NAME ${test}_${_mode} COMMAND ${target} ${OFX_PLUGIN_BUILD_DIR} ${_mode})
    # replaces an OFX_PLUGIN_PATH of the environment, whose plug-ins would be searched too
    set_tests_properties(${test}_${_mode} PROPERTIES ENVIRONMENT "OFX_PLUGIN_PATH=${OFX_PLUGIN_BUILD_DIR}")
  endforeach()
endfunction()

########################################################################
# functional_gridwarp_overlay_* (ctest, BUILD_TESTING): GridWarp's viewer overlay. _geometry:
# tests/gridwarp/functional/overlay_geometry.cpp checks its hit tests, selection rectangle, drags and lines, with no
# host. _drawsuite, _natron and _opengl (OFX_BUILD_HOSTDEMO): overlay_host.cpp sends the build tree's GridWarp the
# actions of a viewer, on hostDemo's host classes, with and without a DrawSuite.
########################################################################
if(BUILD_TESTING AND BUILD_MISC)
  set(_gw_tests functional_gridwarp_overlay_geometry)
  add_executable(functional_gridwarp_overlay_geometry tests/gridwarp/functional/overlay_geometry.cpp
    Distortion/GridWarpOverlay.cpp Distortion/GridWarpMesh.cpp)
  target_link_libraries(functional_gridwarp_overlay_geometry PRIVATE openfx::Support)
  add_test(NAME functional_gridwarp_overlay_geometry COMMAND functional_gridwarp_overlay_geometry)
  if(OFX_BUILD_HOSTDEMO)
    list(APPEND _gw_tests functional_gridwarp_overlay_host)
    ofxmisc_overlay_host_test(functional_gridwarp_overlay_host functional_gridwarp_overlay
      tests/gridwarp/functional/overlay_host.cpp Distortion/GridWarpMesh.cpp)
  endif()
  foreach(_t IN LISTS _gw_tests)
    set_target_properties(${_t} PROPERTIES CXX_STANDARD ${OFX_CXX_STANDARD} CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
    target_include_directories(${_t} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${OFXMISC_SUPPORTEXT_DIR}
      ${OFXMISC_SUPPORTEXT_DIR}/tests/cmake/common)
    ofx_target_optflag(${_t})
  endforeach()
endif()

########################################################################
# functional_generators_transform_* (ctest, BUILD_TESTING, OFX_BUILD_HOSTDEMO): when SectorStar and NoiseOFX show the
# handles of their transform (its tab in Natron, its group in the other hosts), on the host of the tests above.
########################################################################
if(BUILD_TESTING AND BUILD_MISC AND OFX_BUILD_HOSTDEMO)
  ofxmisc_overlay_host_test(functional_generators_transform functional_generators_transform
    tests/generators/functional/transform_overlay.cpp)
  set_target_properties(functional_generators_transform PROPERTIES CXX_STANDARD ${OFX_CXX_STANDARD} CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
  target_include_directories(functional_generators_transform PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${OFXMISC_SUPPORTEXT_DIR}
    ${OFXMISC_SUPPORTEXT_DIR}/tests/cmake/common)
  ofx_target_optflag(functional_generators_transform)
endif()

########################################################################
# functional_lensdistortion_* (ctest, BUILD_TESTING): LensDistortion's analysis (tests/lensdistortion/functional). _lines,
# _solve, _models, _overlay_geometry, _chart, _edges and _findlines: the text of its lines, its solver, the lens models that
# it solves, the geometry of its viewer overlay, its chart detector, its edge detector and its line finder, with no host. _overlay_drawsuite, _overlay_natron and _overlay_opengl (OFX_BUILD_HOSTDEMO): as
# those of GridWarp above. _hostdemo (OFX_BUILD_HOSTDEMO): hostdemo_solve.py presses Solve on lines read in a render of a
# known lens, for each model. _detect (OFX_BUILD_HOSTDEMO): hostdemo_detect.py presses Detect, Find Lines and Snap to
# Edge on images distorted by a known lens.
########################################################################
if(BUILD_TESTING AND BUILD_MISC)
  add_executable(functional_lensdistortion_lines tests/lensdistortion/functional/lines.cpp Distortion/LensLines.cpp)
  add_executable(functional_lensdistortion_solve tests/lensdistortion/functional/solve.cpp Distortion/LensSolve.cpp
    Distortion/DistortionModel.cpp)
  add_executable(functional_lensdistortion_models tests/lensdistortion/functional/models.cpp Distortion/LensModels.cpp
    Distortion/LensSolve.cpp Distortion/DistortionModel.cpp)
  add_executable(functional_lensdistortion_overlay_geometry tests/lensdistortion/functional/overlay_geometry.cpp
    Distortion/LensLinesOverlay.cpp Distortion/DistortionModel.cpp)
  add_executable(functional_lensdistortion_chart tests/lensdistortion/functional/chart.cpp Distortion/LensChart.cpp
    Distortion/ImageBars.cpp Distortion/EdgeDetector.cpp Distortion/LensSolve.cpp Distortion/DistortionModel.cpp)
  add_executable(functional_lensdistortion_edges tests/lensdistortion/functional/edges.cpp Distortion/EdgeDetector.cpp)
  add_executable(functional_lensdistortion_findlines tests/lensdistortion/functional/findlines.cpp
    Distortion/LensFindLines.cpp Distortion/LensSolve.cpp Distortion/LensModels.cpp Distortion/DistortionModel.cpp
    Distortion/EdgeDetector.cpp Distortion/ImageBars.cpp)
  set(_ld_tests functional_lensdistortion_lines functional_lensdistortion_solve functional_lensdistortion_models
    functional_lensdistortion_overlay_geometry functional_lensdistortion_chart
    functional_lensdistortion_edges functional_lensdistortion_findlines)
  foreach(_t IN LISTS _ld_tests)
    target_link_libraries(${_t} PRIVATE openfx::Support)
    add_test(NAME ${_t} COMMAND ${_t})
  endforeach()
  if(OFX_BUILD_HOSTDEMO)
    list(APPEND _ld_tests functional_lensdistortion_overlay_host)
    ofxmisc_overlay_host_test(functional_lensdistortion_overlay_host functional_lensdistortion_overlay
      tests/lensdistortion/functional/overlay_host.cpp Distortion/LensLines.cpp Distortion/DistortionModel.cpp)
    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
      add_test(NAME functional_lensdistortion_hostdemo COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/lensdistortion/functional/hostdemo_solve.py $<TARGET_FILE:hostDemo> ${OFX_PLUGIN_BUILD_DIR}
        ${CMAKE_CURRENT_BINARY_DIR}/functional_lensdistortion_hostdemo.out)
      add_test(NAME functional_lensdistortion_detect COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/lensdistortion/functional/hostdemo_detect.py $<TARGET_FILE:hostDemo> ${OFX_PLUGIN_BUILD_DIR}
        ${CMAKE_CURRENT_BINARY_DIR}/functional_lensdistortion_detect.out)
    endif()
  endif()
  foreach(_t IN LISTS _ld_tests)
    set_target_properties(${_t} PROPERTIES CXX_STANDARD ${OFX_CXX_STANDARD} CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
    target_include_directories(${_t} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${OFXMISC_SUPPORTEXT_DIR}
      ${OFXMISC_SUPPORTEXT_DIR}/tests/cmake/common)
    ofx_target_optflag(${_t})
  endforeach()
endif()

########################################################################
# functional_matchgrade_idt_cxx17, _cxx20 (ctest, BUILD_TESTING): MatchGrade/tests/test_idt.cpp runs
# MatchGrade's Match Different Clip (Pitié) code (MatchGradeIDT.cpp, MatchGradeRegrain.cpp), built as
# C++17 and as C++20 with the plug-ins' code generation, on the synthetic cases of
# MatchGrade/tests/idt_check.py, which compares its results with those of the NumPy reference
# idt_reference.py (MatchGrade.md, section 14.3). Needs a Python 3 with NumPy; not added without one.
########################################################################
if(BUILD_TESTING)
  find_package(Python3 COMPONENTS Interpreter)
  set(_mg_numpy FALSE)
  if(Python3_Interpreter_FOUND)
    execute_process(COMMAND ${Python3_EXECUTABLE} -c "import numpy" RESULT_VARIABLE _mg_numpy_result
      OUTPUT_QUIET ERROR_QUIET)
    if(_mg_numpy_result EQUAL 0)
      set(_mg_numpy TRUE)
    endif()
  endif()
  if(NOT _mg_numpy AND MATCHGRADE_REQUIRE_NUMPY)
    if(Python3_Interpreter_FOUND)
      message(FATAL_ERROR "MATCHGRADE_REQUIRE_NUMPY: ${Python3_EXECUTABLE} has no NumPy (set Python3_EXECUTABLE to a Python 3 with NumPy)")
    else()
      message(FATAL_ERROR "MATCHGRADE_REQUIRE_NUMPY: no Python 3 found (set Python3_EXECUTABLE to a Python 3 with NumPy)")
    endif()
  endif()
  foreach(_std 17 20)
    set(_t functional_matchgrade_idt_cxx${_std})
    add_executable(${_t} MatchGrade/tests/test_idt.cpp MatchGrade/MatchGradeIDT.cpp MatchGrade/MatchGradeIDTAxes.cpp
      MatchGrade/MatchGradeRegrain.cpp MatchGrade/MatchGradeCore.cpp MatchGrade/MatchGradeAnalysis.cpp)
    set_target_properties(${_t} PROPERTIES CXX_STANDARD ${_std} CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
    target_include_directories(${_t} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/MatchGrade ${OFXMISC_SUPPORTEXT_DIR})
    ofx_target_optflag(${_t})
    if(_mg_numpy)
      add_test(NAME ${_t} COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/MatchGrade/tests/idt_check.py
        $<TARGET_FILE:${_t}> ${CMAKE_CURRENT_BINARY_DIR}/${_t}.cases)
    else()
      if(Python3_Interpreter_FOUND)
        message(STATUS "${_t}: ${Python3_EXECUTABLE} has no NumPy, test not added (set Python3_EXECUTABLE to a Python 3 with NumPy)")
      else()
        message(STATUS "${_t}: no Python 3 found, test not added (set Python3_EXECUTABLE to a Python 3 with NumPy)")
      endif()
    endif()
  endforeach()
  # functional_matchgrade_core: MatchGrade/tests/test_core.cpp checks the bases E_k and the .csp
  # round trips (MatchGrade.md, sections 6.4 and 11), and, when CMake finds OpenColorIO, that its
  # readers read the exports as the plug-in applies them
  add_executable(functional_matchgrade_core MatchGrade/tests/test_core.cpp MatchGrade/MatchGradeCore.cpp
    MatchGrade/MatchGradeExport.cpp MatchGrade/MatchGradeAnalysis.cpp)
  set_target_properties(functional_matchgrade_core PROPERTIES CXX_STANDARD ${OFX_CXX_STANDARD} CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
  target_include_directories(functional_matchgrade_core PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/MatchGrade ${OFXMISC_SUPPORTEXT_DIR})
  ofx_target_optflag(functional_matchgrade_core)
  find_package(OpenColorIO CONFIG QUIET)
  set(_mg_ocio "")
  if(OpenColorIO_FOUND)
    set(_mg_ocio OpenColorIO::OpenColorIO)
  else()
    # OpenColorIO's pkg-config file: Debian and Ubuntu (libopencolorio-dev) install its CMake
    # package in /usr/share/cmake, where find_package doesn't look, and whose imported paths are
    # wrong from there (/include, /lib)
    find_package(PkgConfig QUIET)
    if(PKG_CONFIG_FOUND)
      pkg_check_modules(PC_OCIO QUIET IMPORTED_TARGET OpenColorIO)
      if(TARGET PkgConfig::PC_OCIO)
        set(_mg_ocio PkgConfig::PC_OCIO)
      endif()
    endif()
  endif()
  if(_mg_ocio)
    target_compile_definitions(functional_matchgrade_core PRIVATE MATCHGRADE_TEST_OCIO)
    target_link_libraries(functional_matchgrade_core PRIVATE ${_mg_ocio})
    message(STATUS "functional_matchgrade_core: OpenColorIO comparisons built (${_mg_ocio})")
  elseif(MATCHGRADE_REQUIRE_OCIO)
    message(FATAL_ERROR "MATCHGRADE_REQUIRE_OCIO: OpenColorIO not found (neither its CMake package nor its pkg-config file)")
  else()
    message(STATUS "functional_matchgrade_core: no OpenColorIO, its comparisons not built")
  endif()
  add_test(NAME functional_matchgrade_core COMMAND functional_matchgrade_core ${CMAKE_CURRENT_BINARY_DIR})
  # functional_matchgrade_hostdemo (OFX_BUILD_HOSTDEMO): MatchGrade/tests/hostdemo_check.py renders
  # the build tree's MatchGrade on hostDemo: Smoothness 0, and the panel states at the begin-edit
  # and end-edit actions (MatchGrade.md, sections 1.1 and 12.7)
  if(OFX_BUILD_HOSTDEMO AND Python3_Interpreter_FOUND)
    add_test(NAME functional_matchgrade_hostdemo COMMAND ${Python3_EXECUTABLE}
      ${CMAKE_CURRENT_SOURCE_DIR}/MatchGrade/tests/hostdemo_check.py $<TARGET_FILE:hostDemo> ${OFX_PLUGIN_BUILD_DIR}
      ${CMAKE_CURRENT_BINARY_DIR}/functional_matchgrade_hostdemo.out)
  endif()
  # functional_grain_analyze_hostdemo (OFX_BUILD_HOSTDEMO): Grain/tests/hostdemo_analyze.py presses
  # Grain's Analyze Sample on hostDemo, on renders of its own grain with known parameters, and checks
  # the params that it sets and its messages
  if(OFX_BUILD_HOSTDEMO AND Python3_Interpreter_FOUND AND BUILD_MISC)
    add_test(NAME functional_grain_analyze_hostdemo COMMAND ${Python3_EXECUTABLE}
      ${CMAKE_CURRENT_SOURCE_DIR}/Grain/tests/hostdemo_analyze.py $<TARGET_FILE:hostDemo> ${OFX_PLUGIN_BUILD_DIR}
      ${CMAKE_CURRENT_BINARY_DIR}/functional_grain_analyze_hostdemo.out)
  endif()
endif()

########################################################################
# Templates.ofx.bundle (BUILD_TEMPLATES): the model plug-ins (SimpleFilter, MixableFilter,
# MaskableFilter), built only to check that they compile; their identifiers are examples
########################################################################
if(BUILD_TEMPLATES)
  file(GLOB _templates_sources "${PROJECT_SOURCE_DIR}/Templates/*.cpp")
  add_ofx_plugin(Templates SOURCES ${_templates_sources}) # generated Info.plist
  supportext_add_sources(Templates COMPONENTS THREADS MULTIPLANE)
endif()

########################################################################
# DebugProxy.ofx.bundle (BUILD_DEBUGPROXY)
########################################################################
if(BUILD_DEBUGPROXY)
  # not linked with openfx::Support: it uses HostSupport's ofxhBinary and ofxhUtilities, compiled
  # here, and not openfx::HostSupport, which would link expat (for its
  # plug-in cache, which DebugProxy doesn't use) into the bundle, and deploy it
  add_ofx_plugin(DebugProxy INFO_PLIST DebugProxy/Info.plist SOURCES DebugProxy/DebugProxy.cpp
    openfx/HostSupport/src/ofxhBinary.cpp openfx/HostSupport/src/ofxhUtilities.cpp)
  target_include_directories(DebugProxy PRIVATE openfx/HostSupport/include
    ${OFXMISC_SUPPORTEXT_DIR}) # ofxsMacros.h
  target_link_libraries(DebugProxy PRIVATE ${CMAKE_DL_LIBS})
  ofx_deploy_bundle(DebugProxy)
endif()

########################################################################
# plugin_unload_<bundle> (ctest; https://github.com/NatronGitHub/openfx/issues/385, #449): openfx's
# plugin-unload-test (Support/tests/regression/PluginUnloadTest.cpp, not on Windows) loads each
# plug-in binary, lists its plug-ins without a host, checks that it has no thread-local variables
# (macOS: the MH_HAS_TLV_DESCRIPTORS flag, with which dyld never unloads it; Linux: a PT_TLS
# segment, which glibc unloads, but which reveals the same variables) and that dlclose() unloads
# it, twice (it must load again). The dependencies make the build build it (a test doesn't);
# "unload not checked:" (on macOS, an image that dyld never unloads: a dylib with Objective-C
# metadata, or an image with Swift metadata) is a failure here. It is also at the top of the build
# tree (build/plugin-unload-test, not installed), for .github/tools/unloadtest.sh, which runs it
# on the installed bundles: that script is the CI's check, and these ctests are for developers
# (ctest --test-dir build -R plugin_unload). Built whenever openfx defines the target, so that the
# script finds it. DebugProxy is left out: it wraps the binary named by $OFX_DEBUGPROXY_BINARY.
########################################################################
if(TARGET plugin-unload-test)
  enable_testing()
  set_target_properties(plugin-unload-test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_BINARY_DIR}>") # (no per-configuration subdirectory)
  get_property(_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
  foreach(_t IN LISTS _targets)
    get_target_property(_type ${_t} TYPE)
    get_target_property(_suffix ${_t} SUFFIX)
    if(NOT _type STREQUAL "MODULE_LIBRARY" OR NOT _suffix STREQUAL ".ofx" OR _t STREQUAL "DebugProxy")
      continue()
    endif()
    add_dependencies(${_t} plugin-unload-test)
    add_test(NAME plugin_unload_${_t} COMMAND plugin-unload-test "$<TARGET_FILE:${_t}>" "$<TARGET_FILE:${_t}>")
    set_tests_properties(plugin_unload_${_t} PROPERTIES FAIL_REGULAR_EXPRESSION "unload not checked:" TIMEOUT 120)
  endforeach()
endif()

########################################################################
# Arm64X (MSVC, two builds): -DOFXMISC_ARM64X=ARM64|ARM64EC, see cmake/OFXMiscArm64X.cmake
########################################################################
# after the last plug-in target: it applies to all of them
include(cmake/OFXMiscArm64X.cmake)
