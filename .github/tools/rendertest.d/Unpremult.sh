# shellcheck shell=bash
# The renders of Unpremult, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Premult and Unpremult (R, G and B by A by default); Invert uses 1 - A (issue #295)
    "Unpremult|net.sf.openfx.Unpremult|filter|*|mean=0.25,0.5,0.75,0.25||-i Source=solid:0.0625,0.125,0.1875,0.25"
    "Unpremult invert|net.sf.openfx.Unpremult|filter|*|mean=0.25,0.5,0.75,0.75||-i Source=solid:0.0625,0.125,0.1875,0.75 invert=1"

    # Unpremult 3 (the highest version, which hostDemo picks) divides by every alpha in (0, 1), however small (1e-8
    # gives the straight colour), and keeps the colour where alpha is 1 or more (2: the input); Unpremult 2 (-m 2,
    # obsolete) leaves an alpha of at most FLT_EPSILON undivided, and divides by an alpha above 1 (with Invert, an alpha of
    # -1 is 1 - (-1) = 2: kept by 3, divided by 2)
    "Unpremult alpha 1e-8|net.sf.openfx.Unpremult|filter|float|tol=1e-6+mean=0.25,0.5,0.75,1e-8||-i Source=solid:2.5e-9,5e-9,7.5e-9,1e-8"
    "Unpremult alpha above 1|net.sf.openfx.Unpremult|filter|float|tol=1e-6+mean=0.5,1,1.5,2||-i Source=solid:0.5,1,1.5,2"
    "Unpremult invert alpha below 0|net.sf.openfx.Unpremult|filter|float|tol=1e-6+mean=0.5,1,1.5,-1||-i Source=solid:0.5,1,1.5,-1 invert=1"
    # Unpremult 3 keeps the colour where the premult channel is NaN or infinite (by R, with R not processed: in
    # unnan.pfm, R is NaN, then +inf, then 0.5; in unnaninv.pfm with Invert, 1 - R is NaN, then +inf, then 0.5). G is
    # 0.5 on the left half (kept) and 0.25 on the right half (divided by 0.5), so its mean is 0.5; B is 0.75, so its
    # mean is (0.75 + 1.5) / 2. Unpremult 2 makes G NaN where R is NaN, which the mean leaves out, and 0 where the
    # channel is +inf: a mean of 1/3. R holds +inf (or -inf), so its mean is infinite.
    "Unpremult NaN and inf|net.sf.openfx.Unpremult|filter|float|tol=1e-6+mean=inf,0.5,1.125,1||--nonfinite-inputs -i Source=file:unnan.pfm premultChannel=0 NatronOfxParamProcessR=0"
    "Unpremult invert NaN and inf|net.sf.openfx.Unpremult|filter|float|tol=1e-6+mean=-inf,0.5,1.125,1||--nonfinite-inputs -i Source=file:unnaninv.pfm premultChannel=0 NatronOfxParamProcessR=0 invert=1"
    "Unpremult 2 alpha 1e-8|net.sf.openfx.Unpremult|filter|float|tol=1e-6+mean=2.5e-9,5e-9,7.5e-9,1e-8||-m 2 -i Source=solid:2.5e-9,5e-9,7.5e-9,1e-8"
    "Unpremult 2 alpha above 1|net.sf.openfx.Unpremult|filter|float|tol=1e-6+mean=0.25,0.5,0.75,2||-m 2 -i Source=solid:0.5,1,1.5,2"

    # Invert swaps the constant channels (premultChannel 4: 0, 5: 1): Unpremult by 1 - 0 is an identity
    # (Premult is not: the hostDemo input is not PreMultiplied, and Premult changes that state)
    "Unpremult invert 0|net.sf.openfx.Unpremult|filter|*|identity+mean=0.25,0.5,0.75,0.25||-i Source=solid:0.25,0.5,0.75,0.25 premultChannel=4 invert=1"

    # Source and Output are RGBA only (issue #474): the host converts RGB and Alpha inputs to RGBA,
    # and Premult and Unpremult set Output to RGBA only in the general context. hostDemo, as Natron,
    # gives an RGB input an alpha of 1 (Opaque: passed through) and puts an Alpha input in all four
    # channels, so R, G and B are multiplied (Premult: alpha squared) or divided (Unpremult: 1) by it.
    "Unpremult RGB|net.sf.openfx.Unpremult|filter|*|comps=RGBA+premult=UnPreMultiplied+mean=0.25,0.5,0.75,1||--components rgba,rgb,alpha -i Source=solid:0.25,0.5,0.75,0.25#rgb"
    "Unpremult Alpha|net.sf.openfx.Unpremult|filter|*|comps=RGBA+premult=UnPreMultiplied+mean=1,1,1,0.5||--components rgba,rgb,alpha -i Source=solid:0.25,0.5,0.75,0.5#alpha"
)
