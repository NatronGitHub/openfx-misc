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
# CImg/Inpaint/inpaint.h, and, with FFT=pocketfft, CImg/pocketfft_hdronly.h and its licence
# (CIMG_POCKETFFT_LICENCE), at the versions of CImg/CImgVersion.mk. Sets CIMG_DIR,
# CIMGVERSION and CIMG_PATCHES_FROM.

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
cimg_mk_var(CIMG_PATCHES_FROM CIMG_PATCHES_FROM)
set(CIMG_URL "https://raw.githubusercontent.com/dtschump/CImg/${CIMGVERSION}")

# cimg_download(url dest [hint]): download url to dest, or fail with hint (default: the network or
# -DBUILD_CIMG_PLUGINS=OFF)
function(cimg_download url dest)
  set(_hint "Check the network connection and configure again, or configure with -DBUILD_CIMG_PLUGINS=OFF.")
  if(ARGC GREATER 2)
    set(_hint "${ARGV2}")
  endif()
  message(STATUS "Downloading ${url}")
  file(DOWNLOAD "${url}" "${dest}.tmp" STATUS _status TLS_VERIFY ON)
  list(GET _status 0 _code)
  if(NOT _code EQUAL 0)
    file(REMOVE "${dest}.tmp")
    list(GET _status 1 _msg)
    message(FATAL_ERROR "Failed to download ${url}: ${_msg}\n${_hint}")
  endif()
  file(RENAME "${dest}.tmp" "${dest}")
endfunction()

# CImg.h is patched with the scripts of openfx-gmic (CImg/patches, see CImgVersion.mk): CIMG_PATCHES,
# in this order, whatever the FFT (CImg.h is the same for every FFT). Each runs as
# "sh <script> CImg.h" in the directory of the copy, and fails if CImg.h does not have the expected
# code. They need a POSIX sh, awk, head, tr and wc (Linux, macOS, MSYS2; with MSVC, e.g. Git for
# Windows' sh.exe in the PATH, or -DCIMG_PATCH_SH=<path>). With FFT=pocketfft (the default), sh is
# needed at every configure (unless POCKETFFT_PATCHES is empty), not only when CImg.h is
# downloaded: POCKETFFT_PATCHES are applied each time (below).
# A list may be empty, as in openfx-gmic (e.g. after a bump that makes all its patches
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
if(NOT EXISTS "${CIMG_DIR}/Inpaint/inpaint.h")
  find_program(PATCH_EXECUTABLE patch)
  if(NOT PATCH_EXECUTABLE)
    message(FATAL_ERROR "patch is required to prepare CImg/Inpaint/inpaint.h")
  endif()
  cimg_download("${CIMG_URL}/plugins/inpaint.h" "${CIMG_DIR}/Inpaint/inpaint.h")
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
  cimg_download("${CIMG_URL}/CImg.h" "${_cimg_tmp}/CImg.h")
  # the download, before the patches, is checked against CIMG_SHA256 (CImgVersion.mk)
  file(SHA256 "${_cimg_tmp}/CImg.h" _sum)
  if(NOT _sum STREQUAL _cimg_sha256)
    file(REMOVE_RECURSE "${_cimg_tmp}")
    message(FATAL_ERROR "checksum mismatch for ${CIMG_URL}/CImg.h: got ${_sum}, expected "
      "CIMG_SHA256=${_cimg_sha256} (CImg/CImgVersion.mk)")
  endif()
  cimg_apply_patches("${_cimg_applied_patches}" CImg.h "${_cimg_tmp}" "${CIMGVERSION}")
  file(COPY "${_cimg_tmp}/CImg.h" DESTINATION "${CIMG_DIR}")
  file(REMOVE_RECURSE "${_cimg_tmp}")
  # file(COPY) keeps the time of the temporary file: make CImg.h newer than CImg.h.version and
  # Inpaint/inpaint.h
  file(TOUCH "${CIMG_DIR}/CImg.h")
endif()
# reconfigure if another build directory (e.g. with another FFT) changes CImg.h
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CIMG_VERSION_STAMP}")

# pocketfft (FFT=pocketfft): CImg/pocketfft_hdronly.h (next to CImg.h, which includes it when
# cimg_use_pocketfft is defined and cimg_use_fftw3 is not), at POCKETFFTCOMMIT, checked against
# POCKETFFT_SHA256 and patched by POCKETFFT_PATCHES (CImgVersion.mk), as openfx-gmic's
# CMakeLists.txt does, and its licence (BSD-3-Clause, which asks for its notice in binary
# distributions), from the header's first comment, for the bundle's Resources.
if(CIMG_FFT STREQUAL "pocketfft")
  cimg_mk_var(POCKETFFTCOMMIT _pocketfft_commit)
  cimg_mk_var(POCKETFFT_SHA256 _pocketfft_sha256)
  # (if it is empty, the header is used unpatched; the thread_local check below still applies)
  cimg_patch_scripts(POCKETFFT_PATCHES pocketfft_hdronly.h _pocketfft_applied_patches)
  # The unpatched header: CIMG_POCKETFFT if given (downloaded there if missing), else
  # CImg/pocketfft_hdronly.h.orig, cached in the source tree as CImg.h (not tracked by git), so that
  # every build directory of the tree configures offline once it exists. Each is checked against
  # POCKETFFT_SHA256. A source tree from before POCKETFFT_PATCHES has the unpatched header as
  # CImg/pocketfft_hdronly.h: it seeds the cache.
  set(CIMG_POCKETFFT "" CACHE FILEPATH "pocketfft_hdronly.h (at CImg/CImgVersion.mk's POCKETFFTCOMMIT, unpatched), downloaded there if missing")
  set(_pocketfft "${CIMG_DIR}/pocketfft_hdronly.h")
  if(CIMG_POCKETFFT)
    set(_pocketfft_src "${CIMG_POCKETFFT}")
  else()
    set(_pocketfft_src "${CIMG_DIR}/pocketfft_hdronly.h.orig")
    if(NOT EXISTS "${_pocketfft_src}" AND EXISTS "${_pocketfft}")
      file(SHA256 "${_pocketfft}" _sum)
      if(_sum STREQUAL _pocketfft_sha256)
        configure_file("${_pocketfft}" "${_pocketfft_src}" COPYONLY)
      endif()
    endif()
  endif()
  set(_sum "")
  if(EXISTS "${_pocketfft_src}")
    file(SHA256 "${_pocketfft_src}" _sum)
    if(NOT _sum STREQUAL _pocketfft_sha256 AND CIMG_POCKETFFT)
      message(FATAL_ERROR "${_pocketfft_src}: checksum mismatch (got ${_sum}, expected "
        "POCKETFFT_SHA256=${_pocketfft_sha256}, CImg/CImgVersion.mk): remove it")
    endif()
  endif()
  if(NOT _sum STREQUAL _pocketfft_sha256)
    set(_url "https://raw.githubusercontent.com/mreineck/pocketfft/${_pocketfft_commit}/pocketfft_hdronly.h")
    cimg_download("${_url}" "${_pocketfft_src}"
      "Check the network connection and configure again, or download it and configure with -DCIMG_POCKETFFT=<path> (or -DFFT=pow2).")
    file(SHA256 "${_pocketfft_src}" _sum)
    if(NOT _sum STREQUAL _pocketfft_sha256)
      file(REMOVE "${_pocketfft_src}")
      message(FATAL_ERROR "checksum mismatch for ${_url} (got ${_sum})")
    endif()
  endif()
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_pocketfft_src}")
  # The local patches (POCKETFFT_PATCHES, as CIMG_PATCHES above), applied to a copy of the
  # unpatched header at each configure (a fraction of a second): any change of the list or of a
  # script (both configure dependencies) gives a newly patched header, with no stamp to go stale.
  # configure_file only writes CImg/pocketfft_hdronly.h when the result changed. Each script runs
  # as "sh <script> pocketfft_hdronly.h" in the directory of the copy, as in openfx-gmic.
  set(_pocketfft_patch_dir "${CMAKE_CURRENT_BINARY_DIR}/pocketfft/patched")
  file(REMOVE_RECURSE "${_pocketfft_patch_dir}")
  file(MAKE_DIRECTORY "${_pocketfft_patch_dir}")
  configure_file("${_pocketfft_src}" "${_pocketfft_patch_dir}/pocketfft_hdronly.h" COPYONLY)
  cimg_apply_patches("${_pocketfft_applied_patches}" pocketfft_hdronly.h "${_pocketfft_patch_dir}"
    "(POCKETFFTCOMMIT ${_pocketfft_commit})")
  # macOS never unloads a binary that has a thread_local variable
  # (https://github.com/NatronGitHub/openfx-misc/issues/449): POCKETFFTCOMMIT has none since
  # 2b80f5e8, and this checks the result before it is written, whatever POCKETFFT_PATCHES is (an
  # empty list included)
  file(READ "${_pocketfft_patch_dir}/pocketfft_hdronly.h" _text)
  string(FIND "${_text}" "thread_local" _thread_local)
  if(NOT _thread_local EQUAL -1)
    message(FATAL_ERROR "pocketfft_hdronly.h has thread_local once patched, so macOS would never "
      "unload the CImg bundle (https://github.com/NatronGitHub/openfx-misc/issues/449): "
      "POCKETFFTCOMMIT must be a commit without it (2b80f5e8 or later), or POCKETFFT_PATCHES "
      "(CImg/CImgVersion.mk) must remove it")
  endif()
  configure_file("${_pocketfft_patch_dir}/pocketfft_hdronly.h" "${_pocketfft}" COPYONLY)
  file(REMOVE_RECURSE "${_pocketfft_patch_dir}")
  string(FIND "${_text}" "\n*/\n" _end)
  string(SUBSTRING "${_text}" 0 3 _begin)
  if(NOT _begin STREQUAL "/*\n" OR _end LESS 0)
    message(FATAL_ERROR "${_pocketfft}: no licence comment at the top")
  endif()
  math(EXPR _len "${_end} - 2")
  string(SUBSTRING "${_text}" 3 ${_len} _licence) # the lines between "/*" and "*/"
  if(NOT _licence MATCHES "Redistributions in binary form must reproduce")
    message(FATAL_ERROR "${_pocketfft}: the licence comment is not the expected one")
  endif()
  set(CIMG_POCKETFFT_LICENCE "${CMAKE_CURRENT_BINARY_DIR}/generated/Licence_pocketfft.txt")
  file(WRITE "${CIMG_POCKETFFT_LICENCE}.tmp" "${_licence}")
  configure_file("${CIMG_POCKETFFT_LICENCE}.tmp" "${CIMG_POCKETFFT_LICENCE}" COPYONLY)
  file(REMOVE "${CIMG_POCKETFFT_LICENCE}.tmp")
endif()
