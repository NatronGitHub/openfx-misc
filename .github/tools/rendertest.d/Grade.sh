# shellcheck shell=bash
# The renders of Grade, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    "Grade solid|net.sf.openfx.GradePlugin|filter|*|mean=0.5,1,0.25,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none multiply=2,2,2,2"
    "Grade ramp masked|net.sf.openfx.GradePlugin|filter|*|nonconst+changed:Source||-i Source=ramp -i Mask=checker:32 gamma=2,2,2,2"

    # degenerate inputs that used to give NaN pixels, which check() rejects. Grade: gamma 0 maps
    # values above 1 to +inf, its limit, which premultiplied by alpha 0 gives 0 (was NaN).
    "Grade gamma 0 alpha 0|net.sf.openfx.GradePlugin|filter|*|mean=0,0,0,0||-i Source=solid:2,0.5,1,0 -i Mask=none gamma=0,0,0,0 premult=1"
    "Grade gamma 0 up to 1|net.sf.openfx.GradePlugin|filter|float|tol=1e-6+mean=0.5,0.25,1,1||-i Source=solid:0.5,0.25,1,1 -i Mask=none gamma=0,0,0,1"
    "Grade black point = white point|net.sf.openfx.GradePlugin|filter|float|tol=1e-6+mean=2500,1000,0,1||-i Source=solid:0.25,0.1,0,1 -i Mask=none whitePoint=0,0,0,1"

    # Grade: a small gamma above 1 (the tangent, 901; 10^100 in Grade 2), premultiplied by alpha 0
    "Grade gamma 0.01 alpha 0|net.sf.openfx.GradePlugin|filter|*|mean=0,0,0,0||-i Source=solid:10,10,10,0 -i Mask=none gamma=0.01,0.01,0.01,0.01 premult=1"
    # A result beyond the float range is +inf (issue #661; it was FLT_MAX): gamma 0 above 1 (Grade 3 leaves
    # the values up to 1 unchanged);
    # Grade 2's power curve with gamma 0.01, 10^100; Reverse with Multiply 1e-38, 10 / 1e-38. Multiply 0
    # of an infinite red (pixel (0,0) of infsrc unpremultiplies to (inf, 0.5, 0.25)) gives the offset 0.25,
    # premultiplied 0.00025 (0 inf was NaN, which the mix turned into 0)
    "Grade gamma 0 above 1|net.sf.openfx.GradePlugin|filter|float|mean=inf,0.5,1,1||-i Source=solid:2,0.5,1,1 -i Mask=none gamma=0,0,0,1"
    "Grade 2 gamma 0.01 above 1|net.sf.openfx.GradePlugin|filter|float|mean=inf,inf,inf,1||-m 2 -i Source=solid:10,10,10,1 -i Mask=none gamma=0.01,0.01,0.01,1"
    "Grade reverse multiply 1e-38|net.sf.openfx.GradePlugin|filter|float|mean=inf,inf,inf,1||-i Source=solid:10,10,10,1 -i Mask=none multiply=1e-38,1e-38,1e-38,1 reverse=1"
    "Grade multiply 0 infinity|net.sf.openfx.GradePlugin|filter|float|tol=1e-6+max=0.00025,0.0005,0.00025,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 multiply=0,1,1,1 offset=0.25,0,0,0 --frames 0 --window 0,0,1,1"

    # Grade (version 3 unless -m): above 1 the gamma curve is continued by its tangent at 1, as in the
    # tests/nuke reference (1 + (x - 1) / gamma: 2 -> 1.5, 4 -> 2.5 with gamma 2), and Reverse is the inverse
    # of that line. Version 2 keeps the power curve above 1 (sqrt(2), sqrt(4)), so that old projects render
    # the same.
    "Grade gamma above 1|net.sf.openfx.GradePlugin|filter|float|mean=1.5,0.5,2.5,1||-i Source=solid:2,0.25,4,1 -i Mask=none gamma=2,2,2,2"
    "Grade gamma above 1 reverse|net.sf.openfx.GradePlugin|filter|float|mean=2,0.25,4,1||-i Source=solid:1.5,0.5,2.5,1 -i Mask=none gamma=2,2,2,2 reverse=1"
    "Grade 2 gamma above 1|net.sf.openfx.GradePlugin|filter|float|mean=1.4142,0.5,2,1||-m 2 -i Source=solid:2,0.25,4,1 -i Mask=none gamma=2,2,2,2"

    # #271: Fringe applies the effect only at the edge of the mask, with the weight 4 m (1 - m) for a mask m
    # (1 at 0.5: the whole effect; 0.75 at 0.25), and with Invert Mask 1 - 4 m (1 - m) (0.25 at 0.25)
    "Grade fringe mask 0.5|net.sf.openfx.GradePlugin|filter|*|mean=0.5,1,0.25,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=solid:0.5,0.5,0.5,0.5 multiply=2,2,2,2 maskFringe=1"
    "Grade fringe mask 0.25|net.sf.openfx.GradePlugin|filter|*|mean=0.4375,0.875,0.21875,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=solid:0.25,0.25,0.25,0.25 multiply=2,2,2,2 maskFringe=1"
    "Grade fringe inverted mask 0.25|net.sf.openfx.GradePlugin|filter|*|mean=0.3125,0.625,0.15625,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=solid:0.25,0.25,0.25,0.25 multiply=2,2,2,2 maskFringe=1 maskInvert=1"
    # Fringe applies to the raw mask, then Invert Mask, then Mix, and the weight is clamped to [0, 1]: with Mix 0.5,
    # 0.5 (1 + 4 x 0.1 x 1.1) = 0.72 at a mask of -0.1, and 1 at 1.5 (0.5 on the mask clamped to [0, 1])
    "Grade fringe inverted mask -0.1, mix 0.5|net.sf.openfx.GradePlugin|filter|float|mean=0.43,0.86,0.215,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=solid:-0.1,-0.1,-0.1,-0.1 multiply=2,2,2,2 maskFringe=1 maskInvert=1 mix=0.5"
    "Grade fringe inverted mask 1.5, mix 0.5|net.sf.openfx.GradePlugin|filter|float|mean=0.5,1,0.25,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=solid:1.5,1.5,1.5,1.5 multiply=2,2,2,2 maskFringe=1 maskInvert=1 mix=0.5"

    # #271: the (un)premult Invert divides by 1 - alpha (0.4 here) and re-multiplies by it: the square root
    # (gamma 2) of 0.4, 0.1, 0.9, times 0.4
    "Grade invert (un)premult gamma 2|net.sf.openfx.GradePlugin|filter|float|mean=0.252982,0.126491,0.379473,0.6+tol=0.0001||-i Source=solid:0.16,0.04,0.36,0.6 -i Mask=none gamma=2,2,2,2 premult=1 premultInvert=1"
    # The (un)premult rule of Grade 3 (SupportExt #414): with A checked, alpha is left unchanged and the colour is
    # graded unpremultiplied (0.4, 0.8, 1.2 + 0.25) and multiplied back by the input alpha 0.5; at alpha 2, the
    # colour is graded as it is (0.2, 0.4, 0.6 + 0.25), and alpha stays 2. Grade 2 keeps the former rule.
    "Grade unpremult, A checked|net.sf.openfx.GradePlugin|filter|float|mean=0.325,0.525,0.725,0.5+tol=1e-6||-i Source=solid:0.2,0.4,0.6,0.5 -i Mask=none offset=0.25,0.25,0.25,0.25 premult=1 NatronOfxParamProcessA=1"
    "Grade unpremult, alpha 2|net.sf.openfx.GradePlugin|filter|float|mean=0.45,0.65,0.85,2+tol=1e-6||-i Source=solid:0.2,0.4,0.6,2 -i Mask=none offset=0.25,0.25,0.25,0 premult=1"
    "Grade 2 unpremult, alpha 2|net.sf.openfx.GradePlugin|filter|float|mean=0.7,0.9,1.1,2+tol=1e-6||-m 2 -i Source=solid:0.2,0.4,0.6,2 -i Mask=none offset=0.25,0.25,0.25,0 premult=1"
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version: a mask of 1.5 applies the effect
    # fully, a mask of -0.5 leaves the source; the obsolete version extrapolates (source + 1.5 (effect - source))
    "Grade mask 1.5|net.sf.openfx.GradePlugin|filter|float|mean=0.5,1,0.25,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=solid:1.5,1.5,1.5,1.5 multiply=2,2,2,2"
    "Grade mask -0.5|net.sf.openfx.GradePlugin|filter|float|mean=0.25,0.5,0.125,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=solid:-0.5,-0.5,-0.5,-0.5 multiply=2,2,2,2"
    "Grade 2 mask 1.5|net.sf.openfx.GradePlugin|filter|float|mean=0.625,1.25,0.3125,1||-m 2 -i Source=solid:0.25,0.5,0.125,1 -i Mask=solid:1.5,1.5,1.5,1.5 multiply=2,2,2,2"
)
