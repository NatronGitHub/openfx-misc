# shellcheck shell=bash
# The renders of HueKeyer, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # HueKeyer with the default curves (amount 1 for green, sat_thrsh 0.1): a pale green of saturation
    # 0.025 / 0.525 gives the key 0.4762, and the output alpha is 1 - key with Invert (the default, #598)
    # or the key itself without it; the colour is the source's. HueKeyer needs
    # the parametric parameter suite, which hostDemo offers only with --parametric (#569).
    "HueKeyer|net.sf.openfx.HueKeyer|general|short float|tol=0.002+mean=0.5,0.525,0.5,0.5238||--parametric -i Source=solid:0.5,0.525,0.5,1"
    "HueKeyer no invert|net.sf.openfx.HueKeyer|general|short float|tol=0.002+mean=0.5,0.525,0.5,0.4762||--parametric -i Source=solid:0.5,0.525,0.5,1 invert=0"
)
