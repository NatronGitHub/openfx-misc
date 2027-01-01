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
 * The bars around a picture. See ImageBars.h
 */

#include "ImageBars.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <limits>
#include <utility>
#include <vector>

namespace ImageBars {
namespace {
constexpr double kDefaultSensitivity = 0.5;

// Of the edges, for values from 0 to 1 and a sensitivity of 0.5
constexpr double kLowThreshold = 0.015;
constexpr double kHighThreshold = 0.05;

// Bars around the picture (LensAnalysis.md, section 9.1). Lengths are in pixels
constexpr double kMaxBar = 0.4; // of the size of the image
constexpr int kMaxCuts = 2; // on a side: a bar may have two parts, and level stripes would be cut one by one
constexpr int kMaxPasses = 3; // each detects the edges of the whole image
constexpr double kMinBarEdge = 0.05; // of the larger side of the image: what is seen of the side of a bar
constexpr std::size_t kMinCurvePoints = 10; // less is noise
constexpr double kBarBand = 0.5; // the side of a bar is within this
constexpr double kBarAround = 10.; // and few edges are this near to it
constexpr double kBarStraight = 0.7; // the part of these that are in the band
constexpr int kBarBlock = 16; // a bar has the same mean in squares of this size
constexpr double kBarTolerance = 0.025; // within this
constexpr double kBarPlain = 0.9; // over this part of it: it may bear a caption
constexpr int kBarBlur = 8; // nearer to its side, a compression may have left ripples

// A clean bar: its lines of pixels are uniform, and it ends by a step
constexpr double kMaxLineRange = 0.05; // of the values in a line
constexpr double kMinStep = 0.05; // from a line to the next one
constexpr double kMinStepShare = 0.25; // of the pixels of the line that have this step
constexpr int kMixedLines = 2; // left out next to the bar: resizing an image with bars mixes them

enum class Side
{
    eLeft,
    eRight,
    eBottom,
    eTop,
};

constexpr Side kSides[] = {Side::eLeft, Side::eRight, Side::eBottom, Side::eTop};

// An image seen from one of its sides: depth is the distance to that side, and along the position on it
struct SideView
{
    const ImageView& image;
    Side side;

    bool isVertical() const { return side == Side::eLeft || side == Side::eRight; }

    int length() const { return isVertical() ? image.height : image.width; }

    int depth() const { return isVertical() ? image.width : image.height; }

    double depthOf(const EdgeDetector::Point& p) const
    {
        const double d = isVertical() ? p.x : p.y;

        return (side == Side::eRight || side == Side::eTop) ? depth() - d : d;
    }

    double alongOf(const EdgeDetector::Point& p) const { return isVertical() ? p.y : p.x; }

    float at(int d,
             int along) const
    {
        const int across = (side == Side::eRight || side == Side::eTop) ? depth() - 1 - d : d;

        return isVertical() ? image.data[along * image.rowStride + across] : image.data[across * image.rowStride + along];
    }
};

// The number of lines of pixels at a side of the image that are a clean bar: each is uniform, and the picture starts after
// them, by a step along a good part of the side. So the uniform background of a chart isn't a bar
int
cleanBarWidth(const SideView& view,
              double range)
{
    const auto pixel = [&view](int d, int along) {
        const float v = view.at(d, along);

        return std::isfinite(v) ? static_cast<double>(v) : 0.;
    };
    int width = 0;

    if (view.length() < 1) {
        return 0;
    }
    for (int d = 0; d < view.depth(); ++d) {
        int steps = 0;
        for (int a = 0; d > 0 && a < view.length(); ++a) {
            steps += std::fabs( pixel(d, a) - pixel(d - 1, a) ) > kMinStep * range;
        }
        if ( (d > 0) && (steps >= kMinStepShare * view.length()) ) {
            width = d;
        }
        double least = pixel(d, 0), most = least;
        for (int a = 1; a < view.length() && most - least <= kMaxLineRange * range; ++a) {
            least = (std::min)( least, pixel(d, a) );
            most = (std::max)( most, pixel(d, a) );
        }
        if (most - least > kMaxLineRange * range) {
            break;
        }
    }

    return (width > 0) ? (std::min)( width + kMixedLines, view.depth() ) : 0;
}

// Whether the pixels up to this depth have the same value, but for noise and a caption
bool
isPlain(const SideView& view,
        int depth,
        double range)
{
    std::vector<std::pair<double, double>> means; // each with its number of pixels
    double pixels = 0.;

    for (int d = 0; d < depth; d += kBarBlock) {
        for (int a = 0; a < view.length(); a += kBarBlock) {
            const int endD = (std::min)(d + kBarBlock, depth);
            const int endA = (std::min)( a + kBarBlock, view.length() );
            double sum = 0.;
            for (int i = d; i < endD; ++i) {
                for (int j = a; j < endA; ++j) {
                    sum += view.at(i, j);
                }
            }
            if ( std::isfinite(sum) ) { // no edge comes from the others
                const double n = static_cast<double>(endD - d) * (endA - a);
                means.emplace_back(sum / n, n);
                pixels += n;
            }
        }
    }
    if ( means.empty() ) {
        return false;
    }
    const auto middle = means.begin() + static_cast<std::ptrdiff_t>(means.size() / 2);
    std::nth_element( means.begin(), middle, means.end() );
    const double value = middle->first;
    double same = 0.;
    for (const std::pair<double, double>& m : means) {
        same += (std::fabs(m.first - value) <= kBarTolerance * range) ? m.second : 0.;
    }

    return same >= kBarPlain * pixels;
}

// The width of a bar that isn't clean (noisy, compressed, with a blurred side, which is part of it), or 0. Its side is
// straight to a fraction of a pixel, which a line of the scene near there isn't if the lens bends it
int
barWidth(const SideView& view,
         const std::vector<EdgeDetector::Curve>& edges,
         double range)
{
    // what is seen of the edges from that side: the first one at each position
    constexpr double kNone = std::numeric_limits<double>::infinity();
    std::vector<double> first(static_cast<std::size_t>( view.length() ), kNone);
    for (const EdgeDetector::Curve& curve : edges) {
        if (curve.points.size() < kMinCurvePoints) {
            continue;
        }
        for (const EdgeDetector::Point& p : curve.points) {
            double& f = first[static_cast<std::size_t>( std::clamp(view.alongOf(p), 0., view.length() - 1.) )];
            f = (std::min)( f, view.depthOf(p) );
        }
    }
    first.erase( std::remove(first.begin(), first.end(), kNone), first.end() );
    std::sort( first.begin(), first.end() );

    const auto within = [&first](double low, double high) {
        return static_cast<double>( std::upper_bound(first.begin(), first.end(), high) -
                                    std::lower_bound(first.begin(), first.end(), low) );
    };
    // the line with the most points: a caption in the bar has an edge too
    double most = kMinBarEdge * (std::max)(view.image.width, view.image.height);
    int width = 0;
    for (double low : first) {
        if (low > kMaxBar * view.depth()) {
            break;
        }
        const double count = within(low, low + kBarBand);
        if ( (count <= most) || ( count < kBarStraight * within(low - kBarAround, low + kBarBand + kBarAround) ) ) {
            continue;
        }
        const int depth = static_cast<int>(low);
        const int plain = (std::max)(1, depth - (std::min)(kBarBlur, depth / 2));
        if ( isPlain(view, plain, range) ) {
            most = count;
            width = static_cast<int>( std::ceil(low + kBarBand) ) + 1;
        }
    }

    return width;
}
} // namespace

EdgeDetector::Options
edgeOptions(double range,
            double sensitivity)
{
    EdgeDetector::Options options;
    const double factor = range * std::pow(4., 1. - 2. * sensitivity); // 4 times more for 0, and 4 times less for 1

    options.lowThreshold = kLowThreshold * factor;
    options.highThreshold = kHighThreshold * factor;

    return options;
}

Picture
withoutBars(const ImageView& image,
            double range,
            double sensitivity,
            const std::function<bool()>& aborted)
{
    Picture picture = {image, 0, 0};
    if ( (image.width < 1) || (image.height < 1) ) {
        return picture;
    }
    int cuts[std::size(kSides)] = {};
    int widths[std::size(kSides)] = {}; // of what is left out on each side

    // false if there is nothing to cut, or too much
    const auto cut = [&](std::size_t i, int width) {
        const SideView side = {image, kSides[i]};
        ImageView& view = picture.view;
        if ( (width <= 0) || (widths[i] + width > kMaxBar * side.depth()) ) {
            return false;
        }
        ++cuts[i];
        widths[i] += width;
        if (kSides[i] == Side::eLeft) {
            picture.x += width;
            view.data += width;
        } else if (kSides[i] == Side::eBottom) {
            picture.y += width;
            view.data += width * view.rowStride;
        }
        (side.isVertical() ? view.width : view.height) -= width;

        return true;
    };
    // whether one of the sides that can still be cut is
    const auto cutSides = [&](const auto& widthAt) {
        bool isAny = false;
        for (std::size_t i = 0; i < std::size(kSides); ++i) {
            if (cuts[i] < kMaxCuts) {
                isAny = cut( i, widthAt(kSides[i]) ) || isAny;
            }
        }

        return isAny;
    };
    // at a higher sensitivity the noise of a bar has edges, so the default one comes first
    for ( double s : {kDefaultSensitivity, (std::max)(kDefaultSensitivity, sensitivity)} ) {
        // again after a cut: where an edge of the scene meets the side of a bar, one curve may follow both, and hide
        // the bar
        for (int pass = 0; pass < kMaxPasses; ++pass) {
            // a bar may be clean only without the one that it meets in a corner, which has another brightness
            while ( cutSides([&](Side side) { return cleanBarWidth({picture.view, side}, range); }) ) {}
            const ImageView view = picture.view;
            bool mayHaveBar = false; // most images have no plain side, and their edges aren't needed
            for (std::size_t i = 0; i < std::size(kSides); ++i) {
                mayHaveBar = mayHaveBar || ( cuts[i] < kMaxCuts && isPlain({view, kSides[i]}, 1, range) );
            }
            if ( !mayHaveBar || ( aborted && aborted() ) ) {
                break;
            }
            const std::vector<EdgeDetector::Curve> edges = EdgeDetector::detect(view, edgeOptions(range, s), aborted);
            if ( !cutSides([&](Side side) { return barWidth({view, side}, edges, range); }) ) {
                break;
            }
        }
        if (s >= sensitivity) {
            break;
        }
    }

    return picture;
}
} // namespace ImageBars
