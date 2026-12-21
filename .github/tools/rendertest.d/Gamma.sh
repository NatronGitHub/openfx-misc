# shellcheck shell=bash
# The renders of Gamma, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # A Mix below 0 renders as Mix 0 (eMixClamp): an identity
    "Gamma Mix -0.5|net.sf.openfx.GammaPlugin|filter|*|identity||-i Source=ramp -i Mask=none value=0.5,0.5,0.5,0.5 mix=-0.5 --frames 0"
    # Gamma: a Value of 0 (used as 1e-8) gives 0 below 1 and +inf above 1, the limit (issue #661: a result
    # beyond the float range is +inf)
    "Gamma value 0|net.sf.openfx.GammaPlugin|filter|float|mean=0,inf,1,1||-i Source=solid:0.5,2,1,1 -i Mask=none value=0,0,0,1"

    # Gamma 3 (SupportExt #414): with (Un)premult, alpha is left out even with A checked, and the colour is
    # multiplied back by the input alpha: (0.8, 0.6, 0.4)^2, times 0.5. Gamma 2 raised the alpha to the power 2
    # too (0.25), and multiplied by it.
    "Gamma unpremult, A checked|net.sf.openfx.GammaPlugin|filter|float|mean=0.32,0.18,0.08,0.5+tol=1e-6||-i Source=solid:0.4,0.3,0.2,0.5 -i Mask=none premult=1 NatronOfxParamProcessA=1 value=0.5,0.5,0.5,0.5"
    "Gamma 2 unpremult, A checked|net.sf.openfx.GammaPlugin|filter|float|mean=0.16,0.09,0.04,0.25+tol=1e-6||-m 2 -i Source=solid:0.4,0.3,0.2,0.5 -i Mask=none premult=1 NatronOfxParamProcessA=1 value=0.5,0.5,0.5,0.5"
)
