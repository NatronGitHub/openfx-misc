# ***** BEGIN LICENSE BLOCK *****
# This file is part of openfx-misc <https://github.com/NatronGitHub/openfx-misc>,
# (C) 2018-2026 The Natron Developers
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
"""Image helpers shared by the tutorials' figure scripts.

MatchGrade/doc/tutorial_figures.py, CImg/ZDefocus/doc/tutorial_figures.py and
Distortion/doc/tutorial_figures.py read their renders, scale them and encode
them in sRGB with these functions. They are maintainer scripts, which need
NumPy and OpenImageIO's Python bindings and are never shipped in a tutorial's
zip file (unlike download-footage.py, which ships alone and keeps its own
code). Each script finds this module at the top of openfx-misc, from its own
path.
"""

from __future__ import annotations

import numpy as np
import OpenImageIO as oiio


def srgb(linear: np.ndarray) -> np.ndarray:
    """Encodes linear values in sRGB, clipped to [0, 1], NaN as 0.

    This is what the viewer's default display transform does.

    Args:
        linear: The linear values.

    Returns:
        The sRGB code values in [0, 1].
    """
    x = np.clip(np.nan_to_num(linear), 0.0, 1.0)
    return np.where(
        x <= 0.0031308, 12.92 * x, 1.055 * np.power(x, 1.0 / 2.4) - 0.055
    )


def read_rgb(path: str) -> np.ndarray:
    """Reads the RGB channels of an image.

    Args:
        path: The file.

    Returns:
        A float32 array of shape (height, width, 3), rows from the top.

    Raises:
        SystemExit: The file cannot be read.
    """
    buf = oiio.ImageBuf(path)
    if buf.has_error:
        raise SystemExit("%s: %s" % (path, buf.geterror()))
    return np.asarray(buf.get_pixels(oiio.FLOAT))[:, :, :3]


def resize(image: np.ndarray, width: int, height: int) -> np.ndarray:
    """Resizes an image with OpenImageIO's default filter.

    That filter is a Lanczos filter when shrinking.

    Args:
        image: The image, (height, width, channels).
        width: The new width.
        height: The new height.

    Returns:
        The resized image.
    """
    src = oiio.ImageBuf(np.ascontiguousarray(image, dtype=np.float32))
    dst = oiio.ImageBufAlgo.resize(
        src, roi=oiio.ROI(0, width, 0, height, 0, 1, 0, image.shape[2])
    )
    return np.asarray(dst.get_pixels(oiio.FLOAT))
