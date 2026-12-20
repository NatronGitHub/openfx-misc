# shellcheck shell=bash
# The renders of SoftClip, sourced by rendertest.sh (see the format of its test
# list there). Float only: the integer depths have no values above 1.
tests+=(
    # Preserve Hue and Saturation with Softclip Max 1: scaled by 1 / 2; nothing is compressed (Max is not above 1)
    "SoftClip saturation|net.sf.openfx.SoftClip|filter|float|mean=1,0.5,0.25,1+tol=1e-6||-i Source=solid:2,1,0.5,1 conversion=2"
    # no conversion, Softclip Min 0.5, Max 3: x > 0.5 becomes 0.5 + 0.5 t / (1 + t), t = (x - 0.5) / 0.5; alpha unchanged
    "SoftClip compress|net.sf.openfx.SoftClip|filter|float|mean=0.75,0.875,0.25,0.5+tol=1e-6||-i Source=solid:1,2,0.25,0.5 softclipMin=0.5 softclipMax=3"
)
