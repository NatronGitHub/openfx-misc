# shellcheck shell=bash
# The renders of HueCorrect, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # an infinite colour gives the limits of the HSV conversions (openfx-supportext#496), not NaN: pixel (0,0) of
    # infsrc.pfm unpremultiplies to (inf, 0.5, 0.25), and a Hue curve of 1.5 everywhere makes it (inf, inf, 0.25),
    # premultiplied again by its alpha 1e-3; the grey pixels (S = 0) are unchanged. A NaN fails the render.
    "HueCorrect infinite colour|net.sf.openfx.HueCorrect|filter|float|tol=1e-3+mean=inf,inf,0.5,1||--parametric -i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 hue:0=0,1.5,1,1.5 --frames 0"
    "HueCorrect infinite colour, the pixel|net.sf.openfx.HueCorrect|filter|float|tol=1e-9+rtol=1e-4+mean=inf,inf,2.5e-4,1e-3||--parametric -i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 hue:0=0,1.5,1,1.5 --frames 0 --window 0,0,1,1"

    # HueCorrect's own formulas on infinite values give the limits of the pixel's formula, every infinite channel
    # being the same huge value M, and every derived value (the saturation, the luminances) computed from the channels
    # (a NaN fails these renders). The image means check the grey pixels, and the renders of pixel (0,0) alone
    # ("the pixel", premultiplied by its alpha 1e-3) its finite channels:
    # - the gains weighted by an infinite saturation (inf / inf): pixel (0,0) of infneg.pfm unpremultiplies to
    #   (0.5, -inf, 0.25), whose S is inf, and gets the full Luminance gain 0.5, (0.25, -inf, 0.125); the grey pixels
    #   (S = 0, Saturation Threshold 0) get it too
    "HueCorrect infinite saturation|net.sf.openfx.HueCorrect|filter|float|tol=1e-3+mean=0.25,-inf,0.25,1||--parametric -i Source=file:infneg.pfm+infsrc.alpha.pfm -i Mask=none premult=1 hue:2=0,0.5,1,0.5 --frames 0"
    "HueCorrect infinite saturation, the pixel|net.sf.openfx.HueCorrect|filter|float|tol=1e-9+rtol=1e-4+mean=2.5e-4,-inf,1.25e-4,1e-3||--parametric -i Source=file:infneg.pfm+infsrc.alpha.pfm -i Mask=none premult=1 hue:2=0,0.5,1,0.5 --frames 0 --window 0,0,1,1"
    # - Saturation 2 on opposite infinities (+inf - inf): (-inf, inf, 0.25) of infopp.pfm gives (-inf, inf, -inf)
    "HueCorrect Saturation, opposite infinities|net.sf.openfx.HueCorrect|filter|float|tol=1e-3+mean=-inf,inf,-inf,1||--parametric -i Source=file:infopp.pfm+infsrc.alpha.pfm -i Mask=none premult=1 hue:1=0,2,1,2 --frames 0"
    "HueCorrect Saturation, opposite infinities, the pixel|net.sf.openfx.HueCorrect|filter|float|tol=1e-9+rtol=1e-4+mean=-inf,inf,-inf,1e-3||--parametric -i Source=file:infopp.pfm+infsrc.alpha.pfm -i Mask=none premult=1 hue:1=0,2,1,2 --frames 0 --window 0,0,1,1"
    # - Luminance Mix 0.5 with an infinite input and output luminance (inf / inf): (inf, 0.5, 0.25) with the Luminance
    #   gain 2 is (inf, 1, 0.5), whose luminance is twice the input's, so l_in / l_out tends to 1/2 and the factor to
    #   0.75, (inf, 0.75, 0.375), as for the grey pixels, doubled and mixed back to 0.75 of their luminance
    "HueCorrect Luminance Mix, infinite luminance|net.sf.openfx.HueCorrect|filter|float|tol=1e-3+mean=inf,0.75,0.75,1||--parametric -i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 mixLuminanceEnable=1 mixLuminance=0.5 hue:2=0,2,1,2 --frames 0"
    "HueCorrect Luminance Mix, infinite luminance, the pixel|net.sf.openfx.HueCorrect|filter|float|tol=1e-9+rtol=1e-4+mean=inf,7.5e-4,3.75e-4,1e-3||--parametric -i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 mixLuminanceEnable=1 mixLuminance=0.5 hue:2=0,2,1,2 --frames 0 --window 0,0,1,1"
    # - Luminance Mix 1 with a finite input luminance and an infinite output luminance: (-inf, inf, 0.25) with the
    #   Average luminance (l_in = 0.25 / 3) and a Red gain of 0 is (0, inf, 0.25), and the mix scales it to the input's
    #   luminance, (0, 0.25, 0)
    "HueCorrect Luminance Mix, finite input luminance, the pixel|net.sf.openfx.HueCorrect|filter|float|tol=1e-9+rtol=1e-4+mean=0,2.5e-4,0,1e-3||--parametric -i Source=file:infopp.pfm+infsrc.alpha.pfm -i Mask=none premult=1 luminanceMath=5 mixLuminanceEnable=1 mixLuminance=1 hue:3=0,0,1,0 --frames 0 --window 0,0,1,1"
    # - a gain that changes the balance of the infinite channels, then a luminance about them, where float makes no
    #   NaN but would take the wrong sign (every infinite value is the same inf there): (inf, -inf, 0.25) of
    #   infmir.pfm with a Red gain of 4 has the luminance (4 0.2127 - 0.7152) M = 0.1355 M > 0, not -inf. With
    #   Luminance Mix 0.5 the factor is 1 + 0.5 (-0.5025 / 0.1355 - 1) = -1.354, (-inf, inf, -0.338); with
    #   Saturation 0.5, (inf, -inf, inf). The same for version 1 (Red is its curve 2).
    "HueCorrect Red gain and Luminance Mix, opposite infinities, the pixel|net.sf.openfx.HueCorrect|filter|float|tol=1e-9+rtol=1e-3+mean=-inf,inf,-3.384e-4,1e-3||--parametric -i Source=file:infmir.pfm+infsrc.alpha.pfm -i Mask=none premult=1 mixLuminanceEnable=1 mixLuminance=0.5 hue:3=0,4,1,4 --frames 0 --window 0,0,1,1"
    "HueCorrect Red gain and Saturation, opposite infinities, the pixel|net.sf.openfx.HueCorrect|filter|float|tol=1e-9+rtol=1e-4+mean=inf,-inf,inf,1e-3||--parametric -i Source=file:infmir.pfm+infsrc.alpha.pfm -i Mask=none premult=1 hue:1=0,0.5,1,0.5 hue:3=0,4,1,4 --frames 0 --window 0,0,1,1"
    "HueCorrect 1 Red gain and Luminance Mix, opposite infinities, the pixel|net.sf.openfx.HueCorrect|filter|float|tol=1e-9+rtol=1e-3+mean=-inf,inf,-3.384e-4,1e-3||-m 1 --parametric -i Source=file:infmir.pfm+infsrc.alpha.pfm -i Mask=none premult=1 mixLuminanceEnable=1 mixLuminance=0.5 hue:2=0,4,1,4 --frames 0 --window 0,0,1,1"
    # - the red suppression 0.5 above min(G, B) = -inf (-inf + inf): (0.5, -inf, 0.25) gives R = 0.5 (-inf) + 0.5 R,
    #   (-inf, -inf, 0.25)
    "HueCorrect suppression, infinite channel|net.sf.openfx.HueCorrect|filter|float|tol=1e-3+mean=-inf,-inf,0.5,1||--parametric -i Source=file:infneg.pfm+infsrc.alpha.pfm -i Mask=none premult=1 hue:6=0,0.5,1,0.5 --frames 0"
    "HueCorrect suppression, infinite channel, the pixel|net.sf.openfx.HueCorrect|filter|float|tol=1e-9+rtol=1e-4+mean=-inf,-inf,2.5e-4,1e-3||--parametric -i Source=file:infneg.pfm+infsrc.alpha.pfm -i Mask=none premult=1 hue:6=0,0.5,1,0.5 --frames 0 --window 0,0,1,1"
)
