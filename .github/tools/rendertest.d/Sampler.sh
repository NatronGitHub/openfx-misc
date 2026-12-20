# shellcheck shell=bash
# The renders of Sampler, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # the image passes through: an identity at every depth
    "Sampler defaults|net.sf.openfx.Sampler|filter|byte|identity||-i Source=ramp"
    "Sampler defaults|net.sf.openfx.Sampler|filter|float|identity||-i Source=ramp"
    # a sampling (a new point, then Sample Current Frame) leaves it unchanged, with the Samples curves
    # (--parametric) and without them (a host without the parametric parameter suite)
    "Sampler sample|net.sf.openfx.Sampler|filter|float|identity+value:sampler=3,10||-i Source=ramp sampler=3,10 -s sampleCurrent"
    "Sampler sample, parametric|net.sf.openfx.Sampler|filter|float|identity+value:sampler=3,10||--parametric -i Source=ramp sampler=3,10 -s sampleCurrent"
)
