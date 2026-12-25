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
# cimg_download(url dest sha256 sha256_name [hint]): downloads url to dest (TLS verified) and checks
# its SHA-256 against sha256 (sha256_name names it in the error, e.g. "CIMG_SHA256
# (CImg/CImgVersion.mk)"), in up to 3 attempts, 5 s then 15 s apart, as SupportExt's pocketfft fetch:
# a transient HTTP error of the server fails a CI configure otherwise
# (https://github.com/NatronGitHub/openfx-misc/actions/runs/51772545713), and a download of the
# wrong content (an error page, a truncated file) is retried too. After the last attempt it fails
# with the last error: a download error with hint (default: check the network, or
# -DBUILD_CIMG_PLUGINS=OFF), a checksum mismatch with the pin to check. dest is never left with a
# partial or wrong file. CIMG_DOWNLOAD_DELAYS, if set, replaces the two delays (the regression test
# .github/tools/tests/regression/cimg-download-test.sh sets "0;0").
# Included by OFXMiscCImg.cmake; also usable from a cmake -P script.
function(cimg_download url dest sha256 sha256_name)
  set(_hint "Check the network connection and configure again, or configure with -DBUILD_CIMG_PLUGINS=OFF.")
  if(ARGC GREATER 4)
    set(_hint "${ARGV4}")
  endif()
  set(_attempts 3)
  set(_delays 5 15)
  if(DEFINED CIMG_DOWNLOAD_DELAYS)
    set(_delays ${CIMG_DOWNLOAD_DELAYS})
  endif()
  list(LENGTH _delays _ndelays)
  if(_ndelays LESS 2)
    message(FATAL_ERROR "cimg_download: CIMG_DOWNLOAD_DELAYS needs 2 delays (in seconds), not '${_delays}'")
  endif()
  foreach(_attempt RANGE 1 ${_attempts})
    message(STATUS "Downloading ${url} (attempt ${_attempt} of ${_attempts})")
    file(DOWNLOAD "${url}" "${dest}.tmp" STATUS _status TLS_VERIFY ON INACTIVITY_TIMEOUT 60)
    list(GET _status 0 _code)
    set(_error "")
    if(NOT _code EQUAL 0)
      list(GET _status 1 _msg)
      set(_error "could not download it (${_code}: ${_msg})")
      set(_error_hint "${_hint}")
    else()
      file(SHA256 "${dest}.tmp" _sum)
      if(NOT "${_sum}" STREQUAL "${sha256}")
        set(_error "checksum mismatch: got ${_sum}, expected ${sha256_name}=${sha256}")
        string(CONCAT _error_hint "The file at this URL is not the one that ${sha256_name} pins: check "
          "the pin, or whether the file changed upstream.")
      endif()
    endif()
    if("${_error}" STREQUAL "")
      break()
    endif()
    file(REMOVE "${dest}.tmp") # (a partial or wrong file)
    if(_attempt LESS _attempts)
      math(EXPR _index "${_attempt} - 1")
      list(GET _delays ${_index} _delay)
      message(STATUS "${url}: ${_error}: retrying in ${_delay} s")
      execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep ${_delay})
    endif()
  endforeach()
  if(NOT "${_error}" STREQUAL "")
    message(FATAL_ERROR "Failed to download ${url}: ${_error}, after ${_attempts} attempts.\n${_error_hint}")
  endif()
  file(RENAME "${dest}.tmp" "${dest}")
endfunction()
