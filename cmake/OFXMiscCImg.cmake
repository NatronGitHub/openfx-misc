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
# The sources of the CImg plug-ins (included by CMakeLists.txt, with BUILD_CIMG_PLUGINS, after the
# FFT selection, CIMG_FFT): CImg/CImg.h, downloaded at CIMGVERSION and patched as openfx-gmic's,
# and CImg/Inpaint/inpaint.h, at the versions of CImg/CImgVersion.mk. Sets CIMG_DIR, CIMGVERSION
# and CIMG_PATCHES_FROM. pocketfft (FFT=pocketfft) comes from SupportExt's supportext_pocketfft()
# (CMakeLists.txt).

# CImg.h and Inpaint/inpaint.h are not distributed with the sources.
# Download them at the version given in CImg/CImgVersion.mk if they are missing.
set(CIMG_DIR "${CMAKE_CURRENT_SOURCE_DIR}/CImg")
# reconfigure (and download again) when CImgVersion.mk changes
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CIMG_DIR}/CImgVersion.mk")
# cimg_mk_var(NAME VAR): the value of the one-line assignment "NAME=value" of CImgVersion.mk; a
# missing line is an error, but an empty value ("NAME=") is not (an empty patch list is allowed).
# Only CIMGVERSION's value is checked below; an empty checksum or commit fails at the download.
function(cimg_mk_var name var)
  file(STRINGS "${CIMG_DIR}/CImgVersion.mk" _line REGEX "^${name} *=")
  if(NOT _line)
    set(_hint "")
    if(name MATCHES "_PATCHES$")
      set(_hint " (an empty list is \"${name}=\")")
    endif()
    message(FATAL_ERROR "${CIMG_DIR}/CImgVersion.mk has no ${name} line${_hint}")
  endif()
  string(REGEX REPLACE "^${name} *= *" "" _value "${_line}")
  string(STRIP "${_value}" _value)
  set(${var} "${_value}" PARENT_SCOPE)
endfunction()
cimg_mk_var(CIMGVERSION CIMGVERSION)
if(NOT CIMGVERSION MATCHES "^[0-9a-fA-F]+$")
  message(FATAL_ERROR "Could not read CIMGVERSION from ${CIMG_DIR}/CImgVersion.mk")
endif()
cimg_mk_var(CIMG_SHA256 _cimg_sha256)
cimg_mk_var(INPAINT_SHA256 _inpaint_sha256)
cimg_mk_var(CIMG_PATCHES_FROM CIMG_PATCHES_FROM)
# the files' URLs at CIMGVERSION, in the order the download tries them: GitHub's raw file, then the
# jsDelivr CDN's copy of the same commit, on other servers (as SupportExt's pocketfft: a CI runner
# that raw.githubusercontent.com refuses for minutes); the SHA-256 check makes the mirror safe
set(CIMG_URL "https://raw.githubusercontent.com/dtschump/CImg/${CIMGVERSION}")
set(CIMG_MIRROR_URL "https://cdn.jsdelivr.net/gh/dtschump/CImg@${CIMGVERSION}")
set(CIMG_DOWNLOAD_BYPASS "Check the network connection and configure again, or configure with -DBUILD_CIMG_PLUGINS=OFF.")

# supportext_download(): a download from several URLs, checked against its SHA-256, with retries
# (SupportExt's cmake/SupportExtDownload.cmake, also included by SupportExt.cmake)
include("${OFXMISC_SUPPORTEXT_DIR}/cmake/SupportExtDownload.cmake")

# CImg.h is patched with the scripts of openfx-gmic (CImg/patches, see CImgVersion.mk): CIMG_PATCHES,
# in this order, whatever the FFT (CImg.h is the same for every FFT). Each runs as
# "sh <script> CImg.h" in the directory of the copy, and fails if CImg.h does not have the expected
# code. They need a POSIX sh, awk, head, tr and wc (Linux, macOS, MSYS2; with MSVC, e.g. Git for
# Windows' sh.exe in the PATH, or -DCIMG_PATCH_SH=<path>), only when CImg.h is downloaded.
# The list may be empty, as in openfx-gmic (e.g. after a bump that makes all its patches
# unnecessary), but its line must be there.
#
# cimg_patch_scripts(<list> <file> <out>): the scripts of the patch list <list> of CImgVersion.mk,
# which patches <file>, in <out>; each must be an existing patches/<name>.sh, and is a configure
# dependency. An empty list is reported: <file> is used unpatched.
function(cimg_patch_scripts _list _file _out)
  cimg_mk_var(${_list} _value)
  separate_arguments(_scripts UNIX_COMMAND "${_value}")
  if(NOT _scripts)
    message(STATUS "${_list} is empty in CImg/CImgVersion.mk: ${_file} is used unpatched")
  endif()
  foreach(_script IN LISTS _scripts)
    if(NOT _script MATCHES "^patches/[A-Za-z0-9_.-]+\\.sh$" OR NOT EXISTS "${CIMG_DIR}/${_script}")
      message(FATAL_ERROR "${CIMG_DIR}/CImgVersion.mk: ${_list} lists '${_script}', not an existing patches/<name>.sh")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CIMG_DIR}/${_script}")
  endforeach()
  set(${_out} "${_scripts}" PARENT_SCOPE)
endfunction()
# cimg_apply_patches(<scripts> <file> <dir> <context>): runs <scripts> (from cimg_patch_scripts) on
# <dir>/<file>, in order, each as "sh <script> <file>" in <dir>; a failure names <context>. An
# empty list needs no sh.
function(cimg_apply_patches _scripts _file _dir _context)
  if(_scripts AND NOT CIMG_PATCH_SH)
    list(GET _scripts 0 _first)
    message(FATAL_ERROR "sh not found: it is needed to apply CImg/${_first} to ${_file}: put a POSIX "
      "sh in the PATH, or configure with -DCIMG_PATCH_SH=<path to sh>")
  endif()
  foreach(_script IN LISTS _scripts)
    execute_process(COMMAND "${CIMG_PATCH_SH}" "${CIMG_DIR}/${_script}" "${_file}"
      WORKING_DIRECTORY "${_dir}" RESULT_VARIABLE _r)
    if(NOT _r EQUAL 0)
      message(FATAL_ERROR "CImg/${_script} failed on ${_file} ${_context}")
    endif()
  endforeach()
endfunction()
find_program(CIMG_PATCH_SH sh)
cimg_patch_scripts(CIMG_PATCHES CImg.h _cimg_applied_patches)

# Download the headers again when CIMGVERSION, CIMG_PATCHES_FROM or the applied patches change, or
# when a patch script is newer than CImg.h: they are recorded in CImg/CImg.h.version (not tracked
# by git), so that the build directories of one source tree share CImg.h. (Stripped, as the stamp
# that is read back: an empty CIMG_PATCHES leaves no trailing space.)
string(REPLACE ";" " " _cimg_stamp "${CIMGVERSION} ${CIMG_PATCHES_FROM} ${_cimg_applied_patches}")
string(STRIP "${_cimg_stamp}" _cimg_stamp)
set(CIMG_VERSION_STAMP "${CIMG_DIR}/CImg.h.version")
set(_cimg_downloaded "")
if(EXISTS "${CIMG_VERSION_STAMP}")
  file(READ "${CIMG_VERSION_STAMP}" _cimg_downloaded)
  string(STRIP "${_cimg_downloaded}" _cimg_downloaded)
endif()
string(REGEX REPLACE " .*$" "" _cimg_downloaded_version "${_cimg_downloaded}")
if(NOT _cimg_downloaded_version STREQUAL CIMGVERSION)
  file(REMOVE "${CIMG_DIR}/CImg.h" "${CIMG_DIR}/Inpaint/inpaint.h")
elseif(NOT _cimg_downloaded STREQUAL _cimg_stamp)
  file(REMOVE "${CIMG_DIR}/CImg.h")
endif()
foreach(_script IN LISTS _cimg_applied_patches)
  if(EXISTS "${CIMG_DIR}/CImg.h" AND "${CIMG_DIR}/${_script}" IS_NEWER_THAN "${CIMG_DIR}/CImg.h")
    file(REMOVE "${CIMG_DIR}/CImg.h")
  endif()
endforeach()
# Inpaint/inpaint.h is downloaded again when CIMGVERSION changes (above; INPAINT_SHA256 changes
# with it), or when Inpaint/inpaint.h.patch is newer than it
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CIMG_DIR}/Inpaint/inpaint.h.patch")
if(EXISTS "${CIMG_DIR}/Inpaint/inpaint.h" AND
    "${CIMG_DIR}/Inpaint/inpaint.h.patch" IS_NEWER_THAN "${CIMG_DIR}/Inpaint/inpaint.h")
  file(REMOVE "${CIMG_DIR}/Inpaint/inpaint.h")
endif()
if(NOT EXISTS "${CIMG_DIR}/Inpaint/inpaint.h")
  find_program(PATCH_EXECUTABLE patch)
  if(NOT PATCH_EXECUTABLE)
    message(FATAL_ERROR "patch is required to prepare CImg/Inpaint/inpaint.h")
  endif()
  # the download, before the patch, is checked against INPAINT_SHA256 (CImgVersion.mk)
  supportext_download(URLS "${CIMG_URL}/plugins/inpaint.h" "${CIMG_MIRROR_URL}/plugins/inpaint.h"
    FILE "${CIMG_DIR}/Inpaint/inpaint.h" SHA256 "${_inpaint_sha256}"
    NAME "CImg's plugins/inpaint.h at ${CIMGVERSION} (INPAINT_SHA256 of CImg/CImgVersion.mk)"
    BYPASS "${CIMG_DOWNLOAD_BYPASS}")
  execute_process(COMMAND "${PATCH_EXECUTABLE}" -p0 -d "${CIMG_DIR}"
    INPUT_FILE "${CIMG_DIR}/Inpaint/inpaint.h.patch"
    RESULT_VARIABLE _patch_result)
  if(NOT _patch_result EQUAL 0)
    file(REMOVE "${CIMG_DIR}/Inpaint/inpaint.h")
    message(FATAL_ERROR "Failed to apply CImg/Inpaint/inpaint.h.patch")
  endif()
endif()
# The stamp is written before CImg.h. If the download or a patch fails, there is no CImg.h, and the
# next configure tries again.
if(NOT _cimg_downloaded STREQUAL _cimg_stamp)
  file(WRITE "${CIMG_VERSION_STAMP}" "${_cimg_stamp}\n")
endif()
if(NOT EXISTS "${CIMG_DIR}/CImg.h")
  # patched in a temporary directory (the scripts want a file named CImg.h), and only copied to
  # CImg/CImg.h once all the patches are applied: if one fails, there is no CImg.h
  set(_cimg_tmp "${CMAKE_CURRENT_BINARY_DIR}/cimg-patch")
  file(REMOVE_RECURSE "${_cimg_tmp}")
  file(MAKE_DIRECTORY "${_cimg_tmp}")
  # the download, before the patches, is checked against CIMG_SHA256 (CImgVersion.mk)
  supportext_download(URLS "${CIMG_URL}/CImg.h" "${CIMG_MIRROR_URL}/CImg.h"
    FILE "${_cimg_tmp}/CImg.h" SHA256 "${_cimg_sha256}"
    NAME "CImg.h at ${CIMGVERSION} (CIMG_SHA256 of CImg/CImgVersion.mk)"
    BYPASS "${CIMG_DOWNLOAD_BYPASS}")
  cimg_apply_patches("${_cimg_applied_patches}" CImg.h "${_cimg_tmp}" "${CIMGVERSION}")
  file(COPY "${_cimg_tmp}/CImg.h" DESTINATION "${CIMG_DIR}")
  file(REMOVE_RECURSE "${_cimg_tmp}")
  # file(COPY) keeps the time of the temporary file: make CImg.h newer than CImg.h.version and
  # Inpaint/inpaint.h
  file(TOUCH "${CIMG_DIR}/CImg.h")
endif()
# reconfigure if another build directory (e.g. with another FFT) changes CImg.h
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CIMG_VERSION_STAMP}")
