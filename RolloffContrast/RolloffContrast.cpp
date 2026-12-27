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
 * OFX RolloffContrast plugin: a contrast curve with smooth (Bezier) shoulders at both ends.
 */

#include <cmath>
#include <cfloat> // DBL_MAX
#include <algorithm>
#include <vector>

#include "ofxsProcessing.H"
#include "ofxsMaskMix.h"
#include "ofxsRGBAProcessing.h"
#include "ofxsCoords.h"
#include "ofxsMacros.h"
#include "ofxsThreadSuite.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "RolloffContrastOFX"
#define kPluginGrouping "Color"
#define kPluginDescription \
    "Applies the same contrast curve to each selected channel, with smooth shoulders near black and white.\n\n" \
    "The curve is the line y = c (x - m) + m, where c is Contrast and m is Center (the input value that stays " \
    "the same), clamped to [0, 1]. Soft Clip replaces the two ends of that line by shoulders, cubic Bezier " \
    "curves that leave the line smoothly (with the same slope) and reach black and white with a flat tangent. " \
    "The low shoulder starts at the point of the line a fraction Soft Clip of the way from its black crossing " \
    "to the center, the high shoulder a fraction Soft Clip of the way from the center to its white crossing: a " \
    "Soft Clip of 0 is the clamped line, and 1 rolls off the whole curve. When Contrast is below 1, the line " \
    "crosses the sides of the [0, 1] square instead, at L(0) and L(1), and the shoulders join it to (0, b L(0)) " \
    "and (1, 1 - w (1 - L(1))), with b and w the black and white points, with a vertical tangent there; the " \
    "roles of x and y are then swapped in the hints of the shoulder values. " kPluginDescriptionNegative "\n\n" \
    "Each shoulder is set by three values: the black (or white) point, as a fraction of the way from the origin " \
    "(or from (1, 1)) to the line's crossing, and two slope magnitudes, which place the inner control points " \
    "of the Bezier curve. They are computed from Soft Clip (the slope magnitude at the black or white end is " \
    "0.8 - 0.6 Soft Clip, the one at the line is 1, the black and white points are " kPluginDescriptionPoints ") " \
    "unless Override Values is checked. Black and white points below 0 start the shoulders beyond the crossing; " \
    "slope magnitudes outside [0, 1] or points above 1 put the control points of a shoulder out of order: the " \
    "curve is then the Bezier curve of these control points, not clamped, where it may turn back. " \
    kPluginDescriptionOutside "\n\n" \
    "(Un)premult is off by default, and it is not checked when a premultiplied input is connected: A is on by " \
    "default, so the four channels are processed. When it is on, the curve is applied to the unpremultiplied " \
    "values, which are then multiplied again by the input alpha, and the alpha is left as it is: A is not " \
    "processed, and its checkbox is disabled."
#ifdef ROLLOFFCONTRAST_NK_COMPAT
// The compatibility build (see the comment above kRefLutOctaves).
#define kPluginDescriptionNegative "A negative Contrast inverts the image around the center: the line, not " \
    "clamped, with the shoulders of a Contrast below 1."
#define kPluginDescriptionPoints "2^(-10 Soft Clip), or 0 where that is below 0.05"
#define kPluginDescriptionOutside "Soft Clip is not clamped. The pieces of the curve are tested in this order: " \
    "before the start of the low shoulder (black), after the end of the high shoulder (white), the low shoulder, " \
    "the high shoulder, and the line, so that shoulders that overlap or pass the center are cut in that " \
    "order.\n\n" \
    "The curve is read from a table with linear interpolation: 128 points per octave on [Range/1024, Range], " \
    "and a straight segment from 0 to Range/1024; its points above 1 are 1, so that the curve reaches 1 within " \
    "one point above 1. A Range between 0 and 1 evaluates the curve without a table, and a Range of 0 or less " \
    "acts as 1. Values below 0 become 0, and values above Range (above 1 when Range is between 0 and 1) become 1."
#else
#define kPluginDescriptionNegative "A negative Contrast inverts the image around the center: the line, without " \
    "shoulders and not clamped."
#define kPluginDescriptionPoints "2^(-10 Soft Clip)"
#define kPluginDescriptionOutside "Soft Clip is used within [0, 1].\n\n" \
    "Values below 0 get the value of the curve at 0, and values above 1 the value at 1."
#endif
#define kPluginIdentifier "net.sf.openfx.RolloffContrast"
// History:
// version 1.0: initial version, with the (Un)premult rule of the reference host (PremultRuleEnum::ePremultRuleReference,
//              SupportExt #414): with (Un)premult on, alpha is left unprocessed even if A is checked (A is then
//              disabled), and the colour is multiplied back by the input alpha: black where it is 0 or less,
//              processed as it is where it is 1 or more
#define kPluginVersionMajor 1 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

#define kParamRange "range"
#define kParamRangeLabel "Range"
#ifdef ROLLOFFCONTRAST_NK_COMPAT
#define kParamRangeHint "The extent of the curve's lookup table: 128 points per octave over the 10 octaves " \
    "below it, so that a larger Range makes the table coarser near 0. Values above 1 become 1 (within one point " \
    "when Range is above 1). A Range between 0 and 1 evaluates the curve without a table, and a Range of 0 or " \
    "less acts as 1."
#else
#define kParamRangeHint "Has no effect in this build: the curve is evaluated exactly, and is constant below 0 " \
    "and above 1."
#endif

#define kParamContrast "contrast"
#define kParamContrastLabel "Contrast"
#define kParamContrastHint "Slope of the line through Center: above 1 it adds contrast, between 0 and 1 it " \
    "removes some, and below 0 it inverts the image around Center."

#define kParamCenter "center"
#define kParamCenterLabel "Center"
#define kParamCenterHint "The input value that the curve leaves unchanged: contrast is added or removed around it."

#define kParamSoftClip "softClip"
#define kParamSoftClipLabel "Soft Clip"
#define kParamSoftClipHint "How far the shoulders reach from the ends towards Center: 0 gives the clamped line, " \
    "1 rounds off the whole curve, and values in between give softer ends with less clipping."

#define kParamValueOverride "valueOverride"
#define kParamValueOverrideLabel "Override Values"
#define kParamValueOverrideHint "If checked, the values below override the ones computed from Soft Clip."

#define kParamSlopeMagLow1 "slopeMagLow1"
#define kParamSlopeMagLow1Label "Slope Mag 1 Low Shoulder"
#define kParamSlopeMagLow1Hint "Usually from 0 to 1. Places the inner control point of the low shoulder on the " \
    "black side, along the black level, from the black point (0) to the line's black crossing (1)."

#define kParamSlopeMagLow2 "slopeMagLow2"
#define kParamSlopeMagLow2Label "Slope Mag 2 Low Shoulder"
#define kParamSlopeMagLow2Hint "Usually from 0 to 1. Places the inner control point of the low shoulder on the " \
    "line side, along the line, from the start of the shoulder (0) to the line's black crossing (1)."

#define kParamBlackLow "blackLow"
#define kParamBlackLowLabel "Black Point Percentage"
#define kParamBlackLowHint "Usually from 0 to 1. Sets the black point, where the low shoulder starts, as a " \
    "fraction of the way from the origin to the line's black crossing."

#define kParamSlopeMagHigh1 "slopeMagHigh1"
#define kParamSlopeMagHigh1Label "Slope Mag 1 Upper Shoulder"
#define kParamSlopeMagHigh1Hint "Usually from 0 to 1. Places the inner control point of the upper shoulder on the " \
    "line side, along the line, from the start of the shoulder (0) to the line's white crossing (1)."

#define kParamSlopeMagHigh2 "slopeMagHigh2"
#define kParamSlopeMagHigh2Label "Slope Mag 2 Upper Shoulder"
#define kParamSlopeMagHigh2Hint "Usually from 0 to 1. Places the inner control point of the upper shoulder on the " \
    "white side, along the white level, from the white point (0) to the line's white crossing (1)."

#define kParamWhiteHigh "whiteHigh"
#define kParamWhiteHighLabel "White Point Percentage"
#define kParamWhiteHighHint "Usually from 0 to 1. Sets the white point, where the upper shoulder ends, as a " \
    "fraction of the way from (1, 1) to the line's white crossing."

#ifdef OFX_EXTENSIONS_NATRON
#define OFX_COMPONENTS_OK(c) ((c)== ePixelComponentAlpha || (c) == ePixelComponentXY || (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)
#else
#define OFX_COMPONENTS_OK(c) ((c)== ePixelComponentAlpha || (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)
#endif

#ifdef ROLLOFFCONTRAST_NK_COMPAT
// The compatibility build: ROLLOFFCONTRAST_NK_COMPAT is not defined by default, and no build option or parameter
// defines it (set it by hand, -DROLLOFFCONTRAST_NK_COMPAT). It reproduces the reference host's renders, found by
// black-box renders of fine ramps (tests/nuke/cases/RolloffContrast.py), defects included, where the default
// build differs (the KNOWN differences there and the documented renders of the range test):
// - the computed black and white points are 0 where 2^(-10 Soft Clip) is below 0.05 (Soft Clip above 0.432),
//   where the curve jumps as Soft Clip changes;
// - the values below 0 become 0 and those above 1 (above Range) become 1, even where the curve is not 0 at 0 or
//   1 at 1;
// - the curve is read from a coarse table (kRefLutOctaves octaves of kRefLutPerOctave points below Range, and a
//   straight segment from 0), with linear interpolation, which cuts the corners of narrow shoulders and of the
//   vertical tangents of a Contrast below 1; Range sets the table's extent (0 or less is 1; between 0 and 1, no table);
// - beyond the sliders: Soft Clip is not clamped, a negative Contrast has the shoulders of a Contrast below 1,
//   and the pieces of the curve are tested in a fixed order (see RolloffCurve::evalExact), which breaks the
//   curve where the shoulders overlap or pass the center.
// Not reproduced: the reference's renders equal the exact curve at an x up to 1e-4 lower, by an amount that
// varies along the curve (measured, no rule found), which shows near the vertical tangents of a Contrast below 1
// (or negative) and on the steep shoulders of a high Contrast.
#define kRefLutOctaves 10
#define kRefLutPerOctave 128
#define kRefLutSize (1 + kRefLutOctaves * kRefLutPerOctave + 1) // 0, the octaves, and Range
// Computed black and white points below this are 0.
#define kRefMinPoint 0.05
#else
// the cells of the lookup table on [0, 1]; a cell whose linear interpolation is more than kLutTolerance off the
// curve at its middle (where the curve bends within the cell: a vertical tangent at Contrast below 1, a narrow
// shoulder) is evaluated exactly, and so are the first and last cells
#define kLutSize 16384
#define kLutTolerance 2.5e-7
#endif

// The shoulder parameters of one end of the curve (see the plug-in description).
struct ShoulderParams
{
    double slopeEnd;  // the slope magnitude at the black (white) end
    double slopeLine; // the slope magnitude at the line
    double point;     // the black (white) point percentage
};

// The contrast curve: the clamped line, and its two Bezier shoulders (the line alone for a negative contrast).
class RolloffCurve
{
public:
#ifdef ROLLOFFCONTRAST_NK_COMPAT
    RolloffCurve(double contrast,
                 double center,
                 double softClip,
                 const ShoulderParams& low,
                 const ShoulderParams& high,
                 double range)
        : _c(contrast)
        , _m(center)
        , _s(softClip)
        , _range( (range > 0.) ? range : 1. )
        , _lut( (_range >= 1.) ? kRefLutSize : 0 )
    {
        _low.build(_c, _m, _s, low);
        _high.build(_c, 1. - _m, _s, high);
        if (_range >= 1.) {
            // the table's points: 0, then kRefLutPerOctave per octave from Range 2^-kRefLutOctaves up, and Range;
            // the curve is 1 above 1
            _lut[0] = (float)evalExact(0.);
            for (int o = 0; o < kRefLutOctaves; ++o) {
                const double base = std::ldexp(_range, o - kRefLutOctaves);
                for (int j = 0; j < kRefLutPerOctave; ++j) {
                    const double x = base * (1. + (double)j / kRefLutPerOctave);
                    _lut[1 + o * kRefLutPerOctave + j] = (x <= 1.) ? (float)evalExact(x) : 1.f;
                }
            }
            _lut[kRefLutSize - 1] = (_range <= 1.) ? (float)evalExact(_range) : 1.f;
        }
    }

    // the curve at x: 0 below 0, 1 above Range (above 1 for a Range below 1), the table in between (the curve
    // for a Range below 1); NaN stays NaN
    float eval(float x) const
    {
        if (x != x) {
            return x;
        }
        if (x < 0.f) {
            return 0.f;
        }
        if (_range < 1.) {
            return (x > 1.f) ? 1.f : (float)evalExact(x);
        }
        if (x > _range) {
            return 1.f;
        }
        const double r = x / _range; // in [0, 1]
        int e;
        const double mant = std::frexp(r, &e); // r = mant 2^e, mant in [0.5, 1)
        const int o = e - 1 + kRefLutOctaves; // the octave [2^(e - 1), 2^e), from 0
        double y0, y1, t;
        if (r <= 0.) {
            return _lut[0];
        } else if (o < 0) {
            // the straight segment from 0
            y0 = _lut[0];
            y1 = _lut[1];
            t = std::ldexp(r, kRefLutOctaves);
        } else if (o >= kRefLutOctaves) {
            return _lut[kRefLutSize - 1]; // r == 1
        } else {
            const double u = (2. * mant - 1.) * kRefLutPerOctave; // in [0, kRefLutPerOctave)
            const int j = (std::min)( (int)u, kRefLutPerOctave - 1 );
            const int i = 1 + o * kRefLutPerOctave + j;
            y0 = _lut[i];
            y1 = _lut[i + 1];
            t = u - j;
        }

        return (float)( y0 + t * (y1 - y0) );
    }

    // the pieces of the curve, tested in this order: before the start of the low shoulder, after the end of the
    // high shoulder, the low shoulder, the high shoulder, and the line (clamped to [0, 1] but for a negative
    // contrast). Within the sliders, the shoulders end before the center and this is the curve of the default
    // build; beyond them, a shoulder that passes the center cuts the other one.
    double evalExact(double x) const
    {
        if ( _low.active() && (x < _low.xStart()) ) {
            return _low.yStart();
        }
        if ( _high.active() && (1. - x < _high.xStart()) ) {
            return 1. - _high.yStart();
        }
        if ( _low.active() && (x < _low.xEnd()) ) {
            return _low.evalShoulder(x);
        }
        if ( _high.active() && (1. - x < _high.xEnd()) ) {
            return 1. - _high.evalShoulder(1. - x);
        }
        const double y = _c * (x - _m) + _m;

        return (_c < 0.) ? y : (std::min)( (std::max)(y, 0.), 1. );
    }
#else
    RolloffCurve(double contrast,
                 double center,
                 double softClip,
                 const ShoulderParams& low,
                 const ShoulderParams& high)
        : _c(contrast)
        , _m(center)
        , _s( (std::min)( (std::max)(0., softClip), 1. ) )
        , _lut(kLutSize + 1)
        , _exactCell(kLutSize, false)
    {
        // the high end is the low end of the curve rotated by a half turn around (1/2, 1/2): 1 - f(1 - x) has the
        // same contrast, and the center 1 - m
        _low.build(_c, _m, _s, low);
        _high.build(_c, 1. - _m, _s, high);
        for (int i = 0; i <= kLutSize; ++i) {
            _lut[i] = (float)evalExact( (double)i / kLutSize );
        }
        for (int i = 0; i < kLutSize; ++i) {
            const double mid = 0.5 * ( (double)_lut[i] + (double)_lut[i + 1] );
            _exactCell[i] = !(std::fabs( mid - evalExact( (i + 0.5) / kLutSize ) ) <= kLutTolerance);
        }
    }

    // the curve at x: the lookup table on [1/kLutSize, 1 - 1/kLutSize], the exact curve elsewhere; constant
    // below 0 and above 1 (NaN stays NaN)
    float eval(float x) const
    {
        if ( !(x > 1.f / kLutSize) || !(x < 1.f - 1.f / kLutSize) ) {
            if (x != x) {
                return x;
            }

            return (float)evalExact( (std::min)( (std::max)( (double)x, 0. ), 1. ) );
        }
        const float u = x * kLutSize;
        const int i = (std::min)( (int)u, kLutSize - 1 ); // u is in [1, kLutSize - 1]
        if (_exactCell[i]) {
            return (float)evalExact(x);
        }
        const float t = u - i;

        return _lut[i] + t * (_lut[i + 1] - _lut[i]);
    }

    double evalExact(double x) const
    {
        bool onLine;
        const double y = (x <= _m) ? _low.eval(x, &onLine) : 1. - _high.eval(1. - x, &onLine);

        // the line is clamped to [0, 1], except for a negative contrast; a shoulder is not (its control points
        // out of order can take it outside [0, 1])
        return (_c < 0. || !onLine) ? y : (std::min)( (std::max)(y, 0.), 1. );
    }
#endif

private:
    // the low end of a curve: the line y = c (x - m) + m, and its shoulder below the junction
    class Shoulder
    {
    public:
        Shoulder()
            : _c(1.)
            , _m(0.5)
            , _active(false)
#ifdef ROLLOFFCONTRAST_NK_COMPAT
            , _bezierOk(false)
#endif
            , _xStart(0.)
            , _xEnd(0.)
            , _yStart(0.)
        {
            std::fill(_px, _px + 4, 0.);
            std::fill(_py, _py + 4, 0.);
        }

        void build(double c,
                   double m,
                   double s,
                   const ShoulderParams& p)
        {
            _c = c;
            _m = m;
            const double slopeEnd = p.slopeEnd;
            const double slopeLine = p.slopeLine;
            const double point = p.point;
            _active = false;
#ifdef ROLLOFFCONTRAST_NK_COMPAT
            // a Soft Clip of 0 has no shoulder; a negative one has, and a negative contrast takes the
            // construction of a contrast below 1
            if (s == 0.) {
                return;
            }
#else
            if ( !(s > 0.) || !(c >= 0.) ) {
                // no shoulder: the clamped line (for a negative contrast, the inverted line, not clamped)
                return;
            }
#endif
            if (c >= 1.) {
                // the line crosses black at xz, in [0, m] when m is in [0, 1]: the shoulder joins (x0, 0), on the
                // black level, to the line at xj
                const double xz = m - m / c;
                const double xj = xz + s * (m - xz);
                const double x0 = point * xz;
                const double yj = line(xj);
                _px[0] = x0;                               _py[0] = 0.;
                _px[1] = x0 + slopeEnd * (xz - x0);        _py[1] = 0.;
                _px[2] = xj - slopeLine * (xj - xz);       _py[2] = yj - slopeLine * yj;
                _px[3] = xj;                               _py[3] = yj;
                _xStart = x0;
                _xEnd = xj;
                _yStart = 0.;
            } else {
                // the line crosses the left side at yz: the shoulder joins (0, y0), on the left side, to the line
                // at xj, the same construction with x and y swapped
                const double yz = line(0.);
                const double yj = yz + s * (m - yz);
                const double xj = s * m; // line(xj) = yj
                const double y0 = point * yz;
                _px[0] = 0.;                               _py[0] = y0;
                _px[1] = 0.;                               _py[1] = y0 + slopeEnd * (yz - y0);
                _px[2] = xj - slopeLine * xj;              _py[2] = yj - slopeLine * (yj - yz);
                _px[3] = xj;                               _py[3] = yj;
                _xStart = 0.;
                _xEnd = xj;
                _yStart = y0;
            }
            // the Bezier curve is drawn with its control points as given: slope magnitudes outside [0, 1] or a
            // point above 1 put them out of order, and x(t) then turns back (the bisection below picks one of the
            // points), but the curve stays continuous in every parameter. A shoulder of no width (a point far above
            // 1 makes it end before it starts) is the black level up to its end, then the line.
#ifdef ROLLOFFCONTRAST_NK_COMPAT
            // the pieces before the start and after the end apply whatever the values; the Bezier curve only
            // where it is finite (huge values would make an infinite, or NaN, curve: the line instead)
            _active = true;
            _bezierOk = true;
            for (int i = 0; i < 4; ++i) {
                _bezierOk = _bezierOk && (std::fabs(_px[i]) <= 1e6) && (std::fabs(_py[i]) <= 1e6);
            }
#else
            _active = true;
            for (int i = 0; i < 4; ++i) {
                // huge values would make an infinite (or NaN) curve
                _active = _active && (std::fabs(_px[i]) <= 1e6) && (std::fabs(_py[i]) <= 1e6);
            }
#endif
        }

#ifdef ROLLOFFCONTRAST_NK_COMPAT
        bool active() const { return _active; }

        double xStart() const { return _xStart; }

        double xEnd() const { return _xEnd; }

        double yStart() const { return _yStart; }

        // the shoulder at x, as in eval() (the line, clamped to [0, 1] but for a negative contrast, where the
        // Bezier curve is not finite)
        double evalShoulder(double x) const
        {
            if (!_bezierOk) {
                const double y = line(x);

                return (_c < 0.) ? y : (std::min)( (std::max)(y, 0.), 1. );
            }
            if (x <= _xStart) {
                return _yStart;
            }

            return bezier(_py, solve(x));
        }
#endif

        // the low end at x <= m: the line, or the shoulder below its junction; *onLine tells which
        double eval(double x,
                    bool* onLine) const
        {
            *onLine = !_active || (x >= _xEnd);
            if (*onLine) {
                return line(x);
            }
            if (x <= _xStart) {
                return _yStart;
            }

            return bezier(_py, solve(x));
        }

    private:
        // solve x(t) = x by bisection (x(t) is increasing on [0, 1] when the control points are in order): 52
        // halvings reach the double precision of t
        double solve(double x) const
        {
            double lo = 0., hi = 1.;
            for (int i = 0; i < 52; ++i) {
                const double t = 0.5 * (lo + hi);
                if (bezier(_px, t) < x) {
                    lo = t;
                } else {
                    hi = t;
                }
            }

            return 0.5 * (lo + hi);
        }

        double line(double x) const { return _c * (x - _m) + _m; }

        static double bezier(const double p[4],
                             double t)
        {
            const double u = 1. - t;

            return u * u * u * p[0] + 3. * u * u * t * p[1] + 3. * u * t * t * p[2] + t * t * t * p[3];
        }

        double _c, _m;
        bool _active;
#ifdef ROLLOFFCONTRAST_NK_COMPAT
        bool _bezierOk; // the Bezier curve is finite
#endif
        double _xStart, _xEnd, _yStart;
        double _px[4], _py[4];
    };

    double _c, _m, _s;
#ifdef ROLLOFFCONTRAST_NK_COMPAT
    double _range; // the table's extent
#endif
    Shoulder _low, _high;
    std::vector<float> _lut;
#ifndef ROLLOFFCONTRAST_NK_COMPAT
    std::vector<bool> _exactCell; // the cells evaluated exactly
#endif
};

class RolloffContrastProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg;
    const Image *_maskImg;
    OfxsProcessChannels _process;
    const RolloffCurve *_curve;
    bool _premult;
    int _premultChannel;
    bool _premultInvert;
    bool _doMasking;
    double _mix;
    bool _maskInvert;
    bool _maskFringe;

public:
    RolloffContrastProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcImg(NULL)
        , _maskImg(NULL)
        , _curve(NULL)
        , _premult(false)
        , _premultChannel(3)
        , _premultInvert(false)
        , _doMasking(false)
        , _mix(1.)
        , _maskInvert(false)
        , _maskFringe(false)
    {
        OfxsProcessChannels all = { true, true, true, true };
        _process = all;
    }

    void setSrcImg(const Image *v) { _srcImg = v; }

    void setMaskImg(const Image *v, bool maskInvert, bool maskFringe) { _maskImg = v; _maskInvert = maskInvert; _maskFringe = maskFringe; }

    void doMasking(bool v) { _doMasking = v; }

    void setValues(const OfxsProcessChannels& process,
                   const RolloffCurve *curve,
                   bool premult,
                   int premultChannel,
                   bool premultInvert,
                   double mix)
    {
        _process = process;
        _curve = curve;
        _premult = premult;
        _premultChannel = premultChannel;
        _premultInvert = premultInvert;
        _mix = mix;
    }
};

template <class PIX, int nComponents, int maxValue>
class RolloffContrastProcessor
    : public RolloffContrastProcessorBase
{
public:
    RolloffContrastProcessor(ImageEffect &instance)
        : RolloffContrastProcessorBase(instance)
    {
    }

private:
    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        ofxsProcessRGBA<nComponents>(*this, _process.r, _process.g, _process.b, _process.a, procWindow, rs);
    }

public:
    // the template below would hide ImageProcessor::process() (-Woverloaded-virtual)
    using ImageProcessor::process;

    // called by ofxsProcessRGBA()
    template<bool processR, bool processG, bool processB, bool processA>
    void process(const OfxRectI& procWindow, const OfxPointD& rs)
    {
        unused(rs);
        assert(_dstImg && _curve);
        const bool process[4] = { processR, processG, processB, processA };
        float unpPix[4] = {0.f, 0.f, 0.f, 0.f};
        float tmpPix[4] = {0.f, 0.f, 0.f, 0.f};
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }
            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
            for (int x = procWindow.x1; x < procWindow.x2; x++) {
                const PIX *srcPix = (const PIX *)  (_srcImg ? _srcImg->getPixelAddress(x, y) : 0);
                ofxsUnPremult<PIX, nComponents, maxValue>(srcPix, unpPix, _premult, _premultChannel, _premultInvert,
                                                          PremultRuleEnum::ePremultRuleReference);
                for (int c = 0; c < 4; ++c) {
                    tmpPix[c] = process[c] ? _curve->eval(unpPix[c]) : unpPix[c];
                }
                ofxsPremultMaskMixPix<PIX, nComponents, maxValue, true>(tmpPix, _premult, _premultChannel, _premultInvert, x, y, srcPix, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix, _maskFringe,
                                                                        MaskClampEnum::eMaskClampWeight, // the weight mask x Mix is clamped to [0, 1]
                                                                        MixClampEnum::eMixClamp, PremultRuleEnum::ePremultRuleReference);
                ofxsCopyBackUnprocessedChannels<PIX, nComponents, processR, processG, processB, processA>(srcPix, dstPix);
                dstPix += nComponents;
            }
        }
    }
};

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class RolloffContrastPlugin
    : public ImageEffect
{
public:
    RolloffContrastPlugin(OfxImageEffectHandle handle)
        : ImageEffect(handle)
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _maskClip(NULL)
    {
        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (!_dstClip->isConnected() || OFX_COMPONENTS_OK(_dstClip->getPixelComponents())) );
        _srcClip = getContext() == eContextGenerator ? NULL : fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert( (!_srcClip && getContext() == eContextGenerator) ||
                ( _srcClip && (!_srcClip->isConnected() || OFX_COMPONENTS_OK(_srcClip->getPixelComponents())) ) );
        _maskClip = fetchClip(getContext() == eContextPaint ? "Brush" : "Mask");
        assert(!_maskClip || !_maskClip->isConnected() || _maskClip->getPixelComponents() == ePixelComponentAlpha);
        _process = ofxsProcessFetchParams(*this);
        _contrast = fetchDoubleParam(kParamContrast);
        _center = fetchDoubleParam(kParamCenter);
        _softClip = fetchDoubleParam(kParamSoftClip);
#ifdef ROLLOFFCONTRAST_NK_COMPAT
        _range = fetchDoubleParam(kParamRange);
        assert(_range);
#endif
        _valueOverride = fetchBooleanParam(kParamValueOverride);
        _slopeMagLow1 = fetchDoubleParam(kParamSlopeMagLow1);
        _slopeMagLow2 = fetchDoubleParam(kParamSlopeMagLow2);
        _blackLow = fetchDoubleParam(kParamBlackLow);
        _slopeMagHigh1 = fetchDoubleParam(kParamSlopeMagHigh1);
        _slopeMagHigh2 = fetchDoubleParam(kParamSlopeMagHigh2);
        _whiteHigh = fetchDoubleParam(kParamWhiteHigh);
        _premult = fetchBooleanParam(kParamPremult);
        _premultChannel = fetchChoiceParam(kParamPremultChannel);
        _premultInvert = fetchBooleanParam(kParamPremultInvert);
        _mix = fetchDoubleParam(kParamMix);
        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        _maskFringe = fetchBooleanParam(kParamMaskFringe);
        assert(_contrast && _center && _softClip && _valueOverride && _slopeMagLow1 && _slopeMagLow2 && _blackLow &&
               _slopeMagHigh1 && _slopeMagHigh2 && _whiteHigh && _premult && _premultChannel &&
               _premultInvert && _mix && _maskInvert && _maskFringe);
        updateOverride();
        updateProcessAEnabled();
    }

private:
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    template <int nComponents>
    void renderInternal(const RenderArguments &args, BitDepthEnum dstBitDepth);

    void setupAndProcess(RolloffContrastProcessorBase &, const RenderArguments &args);

    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;

    // the channels to process at time: with (Un)premult on, alpha is not processed (PremultRuleEnum::ePremultRuleReference)
    OfxsProcessChannels processedChannels(double time) const
    {
        OfxsProcessChannels process = _process.atTime(time);
        process.a = process.a && !ofxsPremultAlphaLeftOut(_premult, PremultRuleEnum::ePremultRuleReference, time);

        return process;
    }

    // A is disabled while (Un)premult is on
    void updateProcessAEnabled()
    {
        ofxsPremultUpdateProcessAEnabled(_process.a, _premult, PremultRuleEnum::ePremultRuleReference);
    }

    virtual void changedParam(const InstanceChangedArgs & /*args*/, const std::string &paramName) OVERRIDE FINAL
    {
        if (paramName == kParamPremult) {
            updateProcessAEnabled();
        } else if (paramName == kParamValueOverride) {
            updateOverride();
        }
    }

    // the six shoulder values are used only with Override Values
    void updateOverride()
    {
        const bool override = _valueOverride->getValue();
        _slopeMagLow1->setEnabled(override);
        _slopeMagLow2->setEnabled(override);
        _blackLow->setEnabled(override);
        _slopeMagHigh1->setEnabled(override);
        _slopeMagHigh2->setEnabled(override);
        _whiteHigh->setEnabled(override);
    }

private:
    Clip *_dstClip;
    Clip *_srcClip;
    Clip *_maskClip;
    OfxsProcessParams _process;
    DoubleParam *_contrast;
    DoubleParam *_center;
    DoubleParam *_softClip;
#ifdef ROLLOFFCONTRAST_NK_COMPAT
    DoubleParam *_range;
#endif
    BooleanParam *_valueOverride;
    DoubleParam *_slopeMagLow1;
    DoubleParam *_slopeMagLow2;
    DoubleParam *_blackLow;
    DoubleParam *_slopeMagHigh1;
    DoubleParam *_slopeMagHigh2;
    DoubleParam *_whiteHigh;
    BooleanParam* _premult;
    ChoiceParam* _premultChannel;
    BooleanParam* _premultInvert;
    DoubleParam* _mix;
    BooleanParam* _maskApply;
    BooleanParam* _maskInvert;
    BooleanParam* _maskFringe;
};

void
RolloffContrastPlugin::setupAndProcess(RolloffContrastProcessorBase &processor,
                                       const RenderArguments &args)
{
    const double time = args.time;
    auto_ptr<Image> dst( _dstClip->fetchImage(time) );

    if ( !dst.get() ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    BitDepthEnum dstBitDepth = dst->getPixelDepth();
    PixelComponentEnum dstComponents = dst->getPixelComponents();
    if ( ( dstBitDepth != _dstClip->getPixelDepth() ) ||
         ( dstComponents != _dstClip->getPixelComponents() ) ) {
        setPersistentMessage(Message::eMessageError, "", "OFX Host gave image with wrong depth or components");
        throwSuiteStatusException(kOfxStatFailed);
    }
# ifndef NDEBUG
    checkBadRenderScaleOrField(dst, args);
# endif
    auto_ptr<const Image> src( ( _srcClip && _srcClip->isConnected() ) ?
                               _srcClip->fetchImage(time) : 0 );
    if ( src.get() ) {
# ifndef NDEBUG
        checkBadRenderScaleOrField(src, args);
# endif
        if ( (src->getPixelDepth() != dstBitDepth) || (src->getPixelComponents() != dstComponents) ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }
    bool doMasking = ( ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip && _maskClip->isConnected() );
    auto_ptr<const Image> mask(doMasking ? _maskClip->fetchImage(time) : 0);
    if (doMasking) {
        if ( mask.get() ) {
            checkBadRenderScaleOrField(mask, args);
        }
        processor.doMasking(true);
        processor.setMaskImg( mask.get(), _maskInvert->getValueAtTime(time), _maskFringe->getValueAtTime(time) );
    }
    processor.setDstImg( dst.get() );
    processor.setSrcImg( src.get() );
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    const double softClip = _softClip->getValueAtTime(time);
    ShoulderParams low, high;
    if ( _valueOverride->getValueAtTime(time) ) {
        low.slopeEnd = _slopeMagLow1->getValueAtTime(time);
        low.slopeLine = _slopeMagLow2->getValueAtTime(time);
        low.point = _blackLow->getValueAtTime(time);
        high.slopeLine = _slopeMagHigh1->getValueAtTime(time);
        high.slopeEnd = _slopeMagHigh2->getValueAtTime(time);
        high.point = _whiteHigh->getValueAtTime(time);
    } else {
        // the values computed from Soft Clip, the same at both ends
#ifdef ROLLOFFCONTRAST_NK_COMPAT
        // (Soft Clip not clamped, and the points 0 below kRefMinPoint)
        const double s = softClip;
#else
        const double s = (std::min)( (std::max)(softClip, 0.), 1. );
#endif
        low.slopeEnd = 0.8 - 0.6 * s;
        low.slopeLine = 1.;
        low.point = std::pow(2., -10. * s);
#ifdef ROLLOFFCONTRAST_NK_COMPAT
        if (low.point < kRefMinPoint) {
            low.point = 0.;
        }
#endif
        high = low;
    }
#ifdef ROLLOFFCONTRAST_NK_COMPAT
    const RolloffCurve curve(_contrast->getValueAtTime(time), _center->getValueAtTime(time), softClip, low, high,
                             _range->getValueAtTime(time));
#else
    const RolloffCurve curve(_contrast->getValueAtTime(time), _center->getValueAtTime(time), softClip, low, high);
#endif
    const bool premult = _premult->getValueAtTime(time);
    processor.setValues(processedChannels(time), &curve, premult, premult ? _premultChannel->getValueAtTime(time) : 3,
                        _premultInvert->getValueAtTime(time), _mix->getValueAtTime(time));
    processor.process();
}

template <int nComponents>
void
RolloffContrastPlugin::renderInternal(const RenderArguments &args,
                                      BitDepthEnum dstBitDepth)
{
    switch (dstBitDepth) {
    case eBitDepthUByte: {
        RolloffContrastProcessor<unsigned char, nComponents, 255> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthUShort: {
        RolloffContrastProcessor<unsigned short, nComponents, 65535> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthFloat: {
        RolloffContrastProcessor<float, nComponents, 1> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

void
RolloffContrastPlugin::render(const RenderArguments &args)
{
    BitDepthEnum dstBitDepth = _dstClip->getPixelDepth();
    PixelComponentEnum dstComponents = _dstClip->getPixelComponents();

    assert( kSupportsMultipleClipPARs   || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelDepth()       == _dstClip->getPixelDepth() );
    assert(OFX_COMPONENTS_OK(dstComponents));
    if (dstComponents == ePixelComponentRGBA) {
        renderInternal<4>(args, dstBitDepth);
    } else if (dstComponents == ePixelComponentAlpha) {
        renderInternal<1>(args, dstBitDepth);
#ifdef OFX_EXTENSIONS_NATRON
    } else if (dstComponents == ePixelComponentXY) {
        renderInternal<2>(args, dstBitDepth);
#endif
    } else {
        assert(dstComponents == ePixelComponentRGB);
        renderInternal<3>(args, dstBitDepth);
    }
}

bool
RolloffContrastPlugin::isIdentity(const IsIdentityArguments &args,
                                  Clip * &identityClip,
                                  double & /*identityTime*/
                                  , int& /*view*/, std::string& /*plane*/)
{
    const double time = args.time;
    // Contrast 1 without Soft Clip is the identity on [0, 1], and integer images have no values outside it
#ifdef ROLLOFFCONTRAST_NK_COMPAT
    // (a negative Soft Clip has shoulders there; a Range above 1 puts 1 inside a cell of the table, whose point
    // above 1 is 1, so that the identity is not exact there)
    const bool clampOnly = (_contrast->getValueAtTime(time) == 1.) && (_softClip->getValueAtTime(time) == 0.) &&
                           !(_range->getValueAtTime(time) > 1.);
#else
    const bool clampOnly = (_contrast->getValueAtTime(time) == 1.) && !(_softClip->getValueAtTime(time) > 0.);
#endif
    const bool canBeOutside = _srcClip && _srcClip->isConnected() && (_srcClip->getPixelDepth() == eBitDepthFloat);

    if ( (ofxsMixClamped(_mix->getValueAtTime(time), MixClampEnum::eMixClamp) == 0.) ||
         (clampOnly && !canBeOutside) ||
         ( _srcClip && _srcClip->isConnected() &&
           ofxsProcessChannelsNone( processedChannels(time), (int)_srcClip->getPixelComponentCount() ) ) ||
         ofxsMaskRoDExcludesRenderWindow(args, _maskClip, _maskApply, _maskInvert) ) {
        identityClip = _srcClip;

        return true;
    }

    return false;
}

mDeclarePluginFactory(RolloffContrastPluginFactory, {ofxsThreadSuiteCheck();}, {});
void
RolloffContrastPluginFactory::describe(ImageEffectDescriptor &desc)
{
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

    desc.addSupportedContext(eContextFilter);
    desc.addSupportedContext(eContextGeneral);
    desc.addSupportedContext(eContextPaint);
    desc.addSupportedBitDepth(eBitDepthUByte);
    desc.addSupportedBitDepth(eBitDepthUShort);
    desc.addSupportedBitDepth(eBitDepthFloat);

    desc.setSingleInstance(false);
    desc.setHostFrameThreading(false);
    desc.setSupportsMultiResolution(kSupportsMultiResolution);
    desc.setSupportsTiles(kSupportsTiles);
    desc.setTemporalClipAccess(false);
    desc.setRenderTwiceAlways(false);
    desc.setSupportsMultipleClipPARs(kSupportsMultipleClipPARs);
    desc.setSupportsMultipleClipDepths(kSupportsMultipleClipDepths);
    desc.setRenderThreadSafety(kRenderThreadSafety);
#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone); // we have our own channel selector
#endif
}

static void
defineDouble(ImageEffectDescriptor &desc,
             PageParamDescriptor *page,
             const char* name,
             const char* label,
             const char* hint,
             double def,
             double min,
             double max,
             double displayMin,
             double displayMax)
{
    DoubleParamDescriptor *param = desc.defineDoubleParam(name);

    param->setLabel(label);
    param->setHint(hint);
    param->setDefault(def);
    param->setRange(min, max);
    param->setDisplayRange(displayMin, displayMax);
    param->setAnimates(true);
    if (page) {
        page->addChild(*param);
    }
}

void
RolloffContrastPluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                                ContextEnum context)
{
    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);

    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    srcClip->addSupportedComponent(ePixelComponentXY);
#endif
    srcClip->addSupportedComponent(ePixelComponentAlpha);
    srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setIsMask(false);

    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    dstClip->addSupportedComponent(ePixelComponentXY);
#endif
    dstClip->addSupportedComponent(ePixelComponentAlpha);
    dstClip->setSupportsTiles(kSupportsTiles);

    ClipDescriptor *maskClip = (context == eContextPaint) ? desc.defineClip("Brush") : desc.defineClip("Mask");
    maskClip->addSupportedComponent(ePixelComponentAlpha);
    maskClip->setTemporalClipAccess(false);
    if (context != eContextPaint) {
        maskClip->setOptional(true);
    }
    maskClip->setSupportsTiles(kSupportsTiles);
    maskClip->setIsMask(true);

    PageParamDescriptor *page = desc.definePageParam("Controls");

    // all the channels by default
    ofxsProcessDescribeParams(desc, page, ProcessAlphaEnum::eProcessAlphaChecked);
    // Resolve requires range and display range or values are clamped to (-1,1)
    defineDouble(desc, page, kParamRange, kParamRangeLabel, kParamRangeHint, 1., -DBL_MAX, DBL_MAX, 1., 16.);
    defineDouble(desc, page, kParamContrast, kParamContrastLabel, kParamContrastHint, 1., -DBL_MAX, DBL_MAX, 0., 3.);
    defineDouble(desc, page, kParamCenter, kParamCenterLabel, kParamCenterHint, 0.5, -DBL_MAX, DBL_MAX, 0., 1.);
    defineDouble(desc, page, kParamSoftClip, kParamSoftClipLabel, kParamSoftClipHint, 0., -DBL_MAX, DBL_MAX, 0., 1.);
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamValueOverride);
        param->setLabel(kParamValueOverrideLabel);
        param->setHint(kParamValueOverrideHint);
        param->setDefault(false);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
    defineDouble(desc, page, kParamSlopeMagLow1, kParamSlopeMagLow1Label, kParamSlopeMagLow1Hint, 1., -DBL_MAX, DBL_MAX, 0., 1.);
    defineDouble(desc, page, kParamSlopeMagLow2, kParamSlopeMagLow2Label, kParamSlopeMagLow2Hint, 1., -DBL_MAX, DBL_MAX, 0., 1.);
    defineDouble(desc, page, kParamBlackLow, kParamBlackLowLabel, kParamBlackLowHint, 0., -DBL_MAX, DBL_MAX, 0., 1.);
    defineDouble(desc, page, kParamSlopeMagHigh1, kParamSlopeMagHigh1Label, kParamSlopeMagHigh1Hint, 1., -DBL_MAX, DBL_MAX, 0., 1.);
    defineDouble(desc, page, kParamSlopeMagHigh2, kParamSlopeMagHigh2Label, kParamSlopeMagHigh2Hint, 1., -DBL_MAX, DBL_MAX, 0., 1.);
    defineDouble(desc, page, kParamWhiteHigh, kParamWhiteHighLabel, kParamWhiteHighHint, 0., -DBL_MAX, DBL_MAX, 0., 1.);
    ofxsMaskDescribeParams(desc, page, /*maskFringe=*/ true);
    ofxsPremultDescribeParams(desc, page, /*premultInvert=*/ true, PremultRuleEnum::ePremultRuleReference);
    ofxsMixDescribeParams(desc, page);
}

ImageEffect*
RolloffContrastPluginFactory::createInstance(OfxImageEffectHandle handle,
                                             ContextEnum /*context*/)
{
    return new RolloffContrastPlugin(handle);
}

static RolloffContrastPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
