# shellcheck shell=bash
# The renders of Grade, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # (that case also passes without Clamp on byte and short, where the solid is clamped.) With
    # Premultiplied, a colour above alpha unpremultiplies above 1, also on byte and short: R 0.75
    # at alpha 0.5 is 1.5, inverted -0.5, clamped 0, premultiplied 0, mixed 0.5 with the source:
    # 0.375 (0.25 without Clamp). G (1, inverted 0) and B (0.5, inverted 0.5): 0.25
    "Grade solid|net.sf.openfx.GradePlugin|filter|*|mean=0.5,1,0.25,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none multiply=2,2,2,2"
    "Grade ramp masked|net.sf.openfx.GradePlugin|filter|*|nonconst+changed:Source||-i Source=ramp -i Mask=checker:32 gamma=2,2,2,2"

    # degenerate inputs that used to give NaN (or inf) pixels, which check() rejects. Grade:
    # gamma 0 maps values above 1 to FLT_MAX (was +inf), premultiplied by alpha 0 (was NaN).
    "Grade gamma 0 alpha 0|net.sf.openfx.GradePlugin|filter|*|mean=0,0,0,0||-i Source=solid:2,0.5,1,0 -i Mask=none gamma=0,0,0,0 premult=1"

    # Grade: a small gamma (10^100 overflows the float range) is capped to FLT_MAX, as gamma 0
    "Grade gamma 0.01 alpha 0|net.sf.openfx.GradePlugin|filter|*|mean=0,0,0,0||-i Source=solid:10,10,10,0 -i Mask=none gamma=0.01,0.01,0.01,0.01 premult=1"
    "Grade gamma above 1|net.sf.openfx.GradePlugin|filter|float|mean=1.5,0.5,2.5,1||-i Source=solid:2,0.25,4,1 -i Mask=none gamma=2,2,2,2"
    "Grade gamma above 1 reverse|net.sf.openfx.GradePlugin|filter|float|mean=2,0.25,4,1||-i Source=solid:1.5,0.5,2.5,1 -i Mask=none gamma=2,2,2,2 reverse=1"
    "Grade 2 gamma above 1|net.sf.openfx.GradePlugin|filter|float|mean=1.4142,0.5,2,1||-m 2 -i Source=solid:2,0.25,4,1 -i Mask=none gamma=2,2,2,2"

    # #271: Fringe applies the effect only at the edge of the mask, with the weight 4 m (1 - m) for a mask m
    # (1 at 0.5: the whole effect; 0.75 at 0.25), and with Invert Mask 1 - 4 m (1 - m) (0.25 at 0.25)
    "Grade fringe mask 0.5|net.sf.openfx.GradePlugin|filter|*|mean=0.5,1,0.25,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=solid:0.5,0.5,0.5,0.5 multiply=2,2,2,2 maskFringe=1"
    "Grade fringe mask 0.25|net.sf.openfx.GradePlugin|filter|*|mean=0.4375,0.875,0.21875,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=solid:0.25,0.25,0.25,0.25 multiply=2,2,2,2 maskFringe=1"
    "Grade fringe inverted mask 0.25|net.sf.openfx.GradePlugin|filter|*|mean=0.3125,0.625,0.15625,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=solid:0.25,0.25,0.25,0.25 multiply=2,2,2,2 maskFringe=1 maskInvert=1"
    "Grade invert (un)premult gamma 2|net.sf.openfx.GradePlugin|filter|float|mean=0.252982,0.126491,0.379473,0.6+tol=0.0001||-i Source=solid:0.16,0.04,0.36,0.6 -i Mask=none gamma=2,2,2,2 premult=1 premultInvert=1"
)
