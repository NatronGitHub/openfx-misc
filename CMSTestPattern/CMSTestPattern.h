/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of openfx-misc <https://github.com/NatronGitHub/openfx-misc>,
 * (C) 2018-2021 The Natron Developers
 * (C) 2013-2018 INRIA
 *
 * openfx-misc is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * openfx-misc is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with openfx-misc.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
 * ***** END LICENSE BLOCK ***** */

/*
 * The layout of the CMSTestPattern image, which GenerateLUT reads back.
 */

#ifndef openfx_misc_CMSTestPattern_h
#define openfx_misc_CMSTestPattern_h

namespace CMSTestPattern {

// The pattern of a cube size n is one square patch of kPatch x kPatch pixels per entry of the n x n x n
// cube, in rows of `columns` patches from the bottom left: entry i (red fastest, then green, then blue)
// is the patch at column i % columns and row i / columns, of colour (r, g, b) / (n - 1) for i = r + n (g
// + n b). There are columns = ceil(sqrt(n^3)) patches per row, and rows = ceil(n^3 / columns) rows; the
// slots after the last entry are black.
constexpr int kPatch = 7;
// The largest cube size: 444 makes a pattern of 65492 x 65492 pixels.
constexpr int kMaxCubeSize = 444;

// The number of patches per row and of rows of a pattern.
struct Layout
{
    long long columns;
    long long rows;
};

// The layout of cube size n (0 columns and rows for n < 1).
inline Layout
layout(int n)
{
    if (n < 1) {
        return Layout{0, 0};
    }
    const long long entries = (long long)n * n * n;
    long long c = 1;
    while (c * c < entries) {
        ++c;
    }

    return Layout{c, (entries + c - 1) / c};
}

// The cube size whose pattern is width x height pixels, or 0 if there is none.
inline int
cubeSizeOf(long long width,
           long long height)
{
    for (int n = 1; n <= kMaxCubeSize; ++n) {
        const Layout l = layout(n);
        if (l.columns * kPatch > width) {
            break; // the width grows with n
        }
        if ( (l.columns * kPatch == width) && (l.rows * kPatch == height) ) {
            return n;
        }
    }

    return 0;
}

// The value of index i (0 to n - 1) along an axis of the cube.
inline float
cubeValue(int i,
          int n)
{
    return (n > 1) ? (float)i / (float)(n - 1) : 0.f;
}

} // namespace CMSTestPattern

#endif // openfx_misc_CMSTestPattern_h
