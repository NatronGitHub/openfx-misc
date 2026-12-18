# shellcheck shell=bash
# The renders of PIK, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # PIK (version 2): the existing cases below turn RGBA Legal off (on by default since issue #281).
    # RGBA Legal: a color darker than the screen (0.1, 0.2, 0.8; Pick) has the key 0, but the alpha is
    # the luminance of the screen-subtracted color, 0.1526 (0 without it, and in version 1)
    "PIK RGBA legal|net.sf.openfx.PIK|general|float|mean=0.0753,0.1782,0.1268,0.1526||-i Fg=solid:0.1771,0.3818,0.9411,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8"
    "PIK RGBA legal off|net.sf.openfx.PIK|general|float|mean=0.0753,0.1782,0.1268,0||-i Fg=solid:0.1771,0.3818,0.9411,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 rgbal=0"
    "PIK 1 RGBA legal|net.sf.openfx.PIK|general|float|mean=0.0753,0.1782,0.1268,0||-m 1 -i Fg=solid:0.1771,0.3818,0.9411,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 rgbal=1"

    # Luminance Match: a color brighter than the screen is scaled to its luminance for the alpha
    # (0.5831 without it), but the screen subtraction uses the key; with Screen Range 0.5, a dark
    # color is divided by 0.5 (alpha 0, 0.0769 without it)
    "PIK luminance match|net.sf.openfx.PIK|general|float|mean=0.2683,0.2646,0.2665,0.7415||-i Fg=solid:0.31,0.348,0.6,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 lmEnable=1"
    "PIK screen range|net.sf.openfx.PIK|general|float|mean=0,0,0,0||-i Fg=solid:0,0,0.6,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 lmEnable=1 level=0.5"
    "PIK 1 luminance match|net.sf.openfx.PIK|general|float|mean=0.2683,0.2646,0.2665,0.5831||-m 1 -i Fg=solid:0.31,0.348,0.6,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 lmEnable=1"

    # Autolevels: on a blue screen, red is lowered to green for the alpha (1 without it); Magenta
    # keeps red up to blue; on a green screen, Yellow keeps red, halving the part above green
    "PIK autolevels|net.sf.openfx.PIK|general|float|mean=0.8592,0,0,0.6923||-i Fg=solid:0.89,0,0.2,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 autolevels=1"
    "PIK autolevels magenta|net.sf.openfx.PIK|general|float|mean=0.8438,0,0.2308,0.5385||-i Fg=solid:0.89,0,0.6,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 autolevels=1 magenta=1"
    "PIK autolevels green yellow|net.sf.openfx.PIK|general|float|mean=1.1777,0.5108,0.1438,0.8885||-i Fg=solid:1.2,0.6,0.155,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.2,0.8,0.1 autolevels=1 yellow=1"
    "PIK 1 autolevels|net.sf.openfx.PIK|general|float|mean=0.89,0,0.2,1||-m 1 -i Fg=solid:0.89,0,0.2,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 autolevels=1"

    # Autolevels with weights below 0.5: red and green are also limited to blue (alpha 0.7708 without
    # Autolevels, 0.7569 when red was only lowered to green)
    "PIK autolevels weights|net.sf.openfx.PIK|general|float|mean=0.4722,0.3944,0.1778,0.7222||-i Fg=solid:0.5,0.45,0.4,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 autolevels=1 redWeight=0.2 blueGreenWeight=0.3 rgbal=0"

    # Luminance Level 0.5 (with its Enable): the blue excess is weighted by 0.5 in the luminances, so the
    # alpha of a color brighter than the screen is 0.7636 (0.8768 without the Enable, 0.6154 without
    # Luminance Match, and in version 1); only the alpha changes
    "PIK luminance level|net.sf.openfx.PIK|general|float|mean=0.5615,0.6231,0.5923,0.7636||-i Fg=solid:0.6,0.7,0.9,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 lmEnable=1 llEnable=1 luma=0.5 rgbal=0"
    "PIK luminance level off|net.sf.openfx.PIK|general|float|mean=0.5615,0.6231,0.5923,0.8768||-i Fg=solid:0.6,0.7,0.9,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 lmEnable=1 llEnable=0 luma=0.5 rgbal=0"

    # Luminance Level 1 with Screen Range 2: the blue excess of the screen color times 2 (1.2) is capped
    # at 1 (alpha 0.0769 without the cap, 0.2364 without the Enable)
    "PIK luminance level screen range 2|net.sf.openfx.PIK|general|float|mean=0.1154,0.1308,0.1231,0.1354||-i Fg=solid:0.3,0.5,1.6,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 lmEnable=1 llEnable=1 luma=1 level=2 rgbal=0"

    # Luminance Level 0.3 on a green screen: the green excess is weighted by 0.3 (alpha 0.2777 without
    # the Enable)
    "PIK luminance level green|net.sf.openfx.PIK|general|float|mean=0.2692,0.2769,0.2846,0.388||-i Fg=solid:0.5,1.2,0.4,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.2,0.8,0.1 lmEnable=1 llEnable=1 luma=0.3 rgbal=0"
    "PIK 1 luminance level|net.sf.openfx.PIK|general|float|mean=0.5615,0.6231,0.5923,0.6154||-m 1 -i Fg=solid:0.6,0.7,0.9,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 lmEnable=1 llEnable=1 luma=0.5"

    # A screen color with negative components: they count as 0 in the key (alpha 0.1667, 0.6875 in
    # version 1), not in the screen subtraction (red and green above 1); RGBA Legal raises alpha to 1
    "PIK negative screen color|net.sf.openfx.PIK|general|float|mean=1.0167,1.1167,0.65,1||-i Fg=solid:0.6,0.7,0.9,1 -i PFg=none -i C=solid:-0.5,-0.5,0.3,1 -i Bg=none -i InM=none -i OutM=none screenType=1"
    "PIK negative screen color RGBA legal off|net.sf.openfx.PIK|general|float|mean=1.0167,1.1167,0.65,0.1667||-i Fg=solid:0.6,0.7,0.9,1 -i PFg=none -i C=solid:-0.5,-0.5,0.3,1 -i Bg=none -i InM=none -i OutM=none screenType=1 rgbal=0"
    "PIK 1 negative screen color|net.sf.openfx.PIK|general|float|mean=0.7563,0.8562,0.8062,0.6875||-m 1 -i Fg=solid:0.6,0.7,0.9,1 -i PFg=none -i C=solid:-0.5,-0.5,0.3,1 -i Bg=none -i InM=none -i OutM=none screenType=1"

    # Luminance Match with a Screen Range of 0: opaque, without screen subtraction (the output is Fg)
    "PIK screen range 0|net.sf.openfx.PIK|general|float|mean=0.31,0.348,0.6,1||-i Fg=solid:0.31,0.348,0.6,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 lmEnable=1 level=0"

    # PIK: a soft screen replace color with zero Rec.709 luminance (was 0/0 = NaN where alpha
    # is raised to 1 by Clip White, or a huge color with FMA contraction, e.g. on arm64): white
    "PIK replace color lum 0|net.sf.openfx.PIK|general|float|comps=RGBA+mean=0.0045,0.0045,0.0045,1||-i Fg=solid:0,0,0.25,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0,0,1 screenClipMax=0.5 screenReplaceColor=0.072175,0,-0.2126729 rgbal=0"

    # PIK without Screen Subtraction (issue #633): the matte of Fg (0.3, 0.3, 0.56) against the Pick colour
    # (0.1, 0.2, 0.8) is 0.6, and Fg is premultiplied by it before the clip and the masks. Clip Black 0.4
    # lowers the matte to 1/3: F/3 (it was F/9/0.6). Clip White 0.5 raises it to 1, Hard Color adds 0.4 R:
    # 0.6 F + 0.4 R (it was F + 0.4 R). An outside mask of 0.5 multiplies it by 0.5, to 0.3: 0.3 F (version
    # 1 lowers it to 0.5: F/2; it was F/4/0.6).
    "PIK no screen subtraction clip lowers|net.sf.openfx.PIK|general|float|mean=0.1,0.1,0.1867,0.3333+tol=0.0005||-i Fg=solid:0.3,0.3,0.56,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 ss=0 rgbal=0 screenClipMin=0.4"
    "PIK no screen subtraction clip raises hard color|net.sf.openfx.PIK|general|float|mean=0.54,0.38,0.376,1+tol=0.0005||-i Fg=solid:0.3,0.3,0.56,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 ss=0 rgbal=0 screenClipMax=0.5 screenReplace=2 screenReplaceColor=0.9,0.5,0.1"
    "PIK no screen subtraction outside mask|net.sf.openfx.PIK|general|float|mean=0.09,0.09,0.168,0.3+tol=0.0005||-i Fg=solid:0.3,0.3,0.56,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=solid:0.5,0.5,0.5,0.5 screenType=2 color=0.1,0.2,0.8 ss=0 rgbal=0"
    "PIK 1 no screen subtraction clip lowers|net.sf.openfx.PIK|general|float|mean=0.1,0.1,0.1867,0.3333+tol=0.0005||-m 1 -i Fg=solid:0.3,0.3,0.56,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 ss=0 rgbal=0 screenClipMin=0.4"
    "PIK 1 no screen subtraction clip raises hard color|net.sf.openfx.PIK|general|float|mean=0.54,0.38,0.376,1+tol=0.0005||-m 1 -i Fg=solid:0.3,0.3,0.56,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 ss=0 rgbal=0 screenClipMax=0.5 screenReplace=2 screenReplaceColor=0.9,0.5,0.1"
    "PIK 1 no screen subtraction outside mask|net.sf.openfx.PIK|general|float|mean=0.15,0.15,0.28,0.5+tol=0.0005||-m 1 -i Fg=solid:0.3,0.3,0.56,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=solid:0.5,0.5,0.5,0.5 screenType=2 color=0.1,0.2,0.8 ss=0 rgbal=0"
    # Version 2 combines the masks with the matte as coverages, and Replace Source puts back the colour that
    # the screen subtraction removed. Fg (0.3, 0.3, 0.56) on the Pick colour (0.1, 0.2, 0.8): the matte is
    # 0.6, the screen-subtracted colour D = (0.26, 0.22, 0.24). Outside mask 0.5: matte 0.6 * 0.5 = 0.3,
    # colour D * 0.5 (version 1: matte min(0.6, 0.5), colour D * 0.5 / 0.6).
    "PIK outside mask|net.sf.openfx.PIK|general|float|mean=0.13,0.11,0.12,0.3+tol=0.0005||-i Fg=solid:0.3,0.3,0.56,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=solid:0.5,0.5,0.5,0.5 screenType=2 color=0.1,0.2,0.8 rgbal=0"
    "PIK 1 outside mask|net.sf.openfx.PIK|general|float|mean=0.2167,0.1833,0.2,0.5+tol=0.0005||-m 1 -i Fg=solid:0.3,0.3,0.56,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=solid:0.5,0.5,0.5,0.5 screenType=2 color=0.1,0.2,0.8 rgbal=0"
    # Inside mask 0.5, Hard Color R = (0.9, 0.5, 0.1): matte 0.6 + 0.5 * 0.4 = 0.8, colour halfway from D to
    # the opaque pixel D + 0.4 R, i.e. D + 0.2 R (version 1: the matte is already above the mask: D, 0.6)
    "PIK inside mask hard color|net.sf.openfx.PIK|general|float|mean=0.44,0.32,0.26,0.8+tol=0.0005||-i Fg=solid:0.3,0.3,0.56,1 -i PFg=none -i C=none -i Bg=none -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenType=2 color=0.1,0.2,0.8 rgbal=0 insideReplace=2 insideReplaceColor=0.9,0.5,0.1"
    "PIK 1 inside mask hard color|net.sf.openfx.PIK|general|float|mean=0.26,0.22,0.24,0.6+tol=0.0005||-m 1 -i Fg=solid:0.3,0.3,0.56,1 -i PFg=none -i C=none -i Bg=none -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenType=2 color=0.1,0.2,0.8 rgbal=0 insideReplace=2 insideReplaceColor=0.9,0.5,0.1"
    # the same after Clip Black 0.3 (None) lowered the matte to 3/7 and the colour to D * 5/7: matte
    # 3/7 + 0.5 * 4/7 = 5/7, colour halfway from D * 5/7 to D + 0.4 R
    "PIK inside mask after clip|net.sf.openfx.PIK|general|float|mean=0.4029,0.2886,0.2257,0.7143+tol=0.0005||-i Fg=solid:0.3,0.3,0.56,1 -i PFg=none -i C=none -i Bg=none -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenType=2 color=0.1,0.2,0.8 rgbal=0 screenClipMin=0.3 screenReplace=0 insideReplace=2 insideReplaceColor=0.9,0.5,0.1"
    # Inside mask 0.5, Source: halfway from D to the opaque pixel, Fg
    "PIK inside mask source|net.sf.openfx.PIK|general|float|mean=0.28,0.26,0.4,0.8+tol=0.0005||-i Fg=solid:0.3,0.3,0.56,1 -i PFg=none -i C=none -i Bg=none -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenType=2 color=0.1,0.2,0.8 rgbal=0 insideReplace=1"
    # Add to Inside Mask with an Fg alpha of 0.5 and an inside mask of 0.5: the mask is their union, 0.75,
    # and the matte 0.6 + 0.75 * 0.4 = 0.9 (version 1: max(0.5, 0.5) is below the matte: 0.6)
    "PIK source alpha add to inside mask|net.sf.openfx.PIK|general|float|mean=0.26,0.22,0.24,0.9+tol=0.0005||-i Fg=solid:0.3,0.3,0.56,0.5 -i PFg=none -i C=none -i Bg=none -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenType=2 color=0.1,0.2,0.8 rgbal=0 sourceAlphaHandling=1 insideReplace=0"
    # Version 1, with Add to Inside Mask (Inside Replace None) and with Inside Replace Source: the inside
    # mask, max(0.5, 0.5) in the first, is below the matte, which stays 0.6, with the colour D
    "PIK 1 source alpha add to inside mask|net.sf.openfx.PIK|general|float|mean=0.26,0.22,0.24,0.6+tol=0.0005||-m 1 -i Fg=solid:0.3,0.3,0.56,0.5 -i PFg=none -i C=none -i Bg=none -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenType=2 color=0.1,0.2,0.8 rgbal=0 sourceAlphaHandling=1 insideReplace=0"
    "PIK 1 inside mask source|net.sf.openfx.PIK|general|float|mean=0.26,0.22,0.24,0.6+tol=0.0005||-m 1 -i Fg=solid:0.3,0.3,0.56,1 -i PFg=none -i C=none -i Bg=none -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenType=2 color=0.1,0.2,0.8 rgbal=0 insideReplace=1"
    # RGBA Legal on, Fg (0.8, 0.8, 1.1): the key gives a0 = 1 - 0.3 / 0.65 = 0.5385 and D = (0.7538,
    # 0.7077, 0.7308), whose luminance 0.7192 is the matte. Inside mask 0.5, Hard Color R = (0.9, 0.5,
    # 0.1): matte 0.7192 + 0.5 * 0.2808 = 0.8596; the opaque pixel is built from a0, D + (1 - a0) R, so the
    # colour is D + 0.2308 R (from the legalised matte, it would be D + 0.1404 R)
    "PIK inside mask RGBA legal|net.sf.openfx.PIK|general|float|mean=0.9615,0.8231,0.7538,0.8596+tol=0.0005||-i Fg=solid:0.8,0.8,1.1,1 -i PFg=none -i C=none -i Bg=none -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenType=2 color=0.1,0.2,0.8 insideReplace=2 insideReplaceColor=0.9,0.5,0.1"
    # Clip White 0.5 raises the matte from 0.6 to 1 with Screen Replace Source: the colour is Fg, all that
    # the screen subtraction removed is put back (version 1: D + 0.4 Fg); Clip White 0.8 raises it to 0.75,
    # which puts back 0.15 / 0.4 of Fg - D
    "PIK screen replace source|net.sf.openfx.PIK|general|float|mean=0.3,0.3,0.56,1+tol=0.0005||-i Fg=solid:0.3,0.3,0.56,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 rgbal=0 screenClipMax=0.5 screenReplace=1"
    "PIK screen replace source partial|net.sf.openfx.PIK|general|float|mean=0.275,0.25,0.36,0.75+tol=0.0005||-i Fg=solid:0.3,0.3,0.56,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 rgbal=0 screenClipMax=0.8 screenReplace=1"
    "PIK 1 screen replace source|net.sf.openfx.PIK|general|float|mean=0.38,0.34,0.464,1+tol=0.0005||-m 1 -i Fg=solid:0.3,0.3,0.56,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 rgbal=0 screenClipMax=0.5 screenReplace=1"

    # PIK with Clamp off (issue #654): Fg (0.1, 0.2, 1.2) is bluer than the Pick colour (0.1, 0.2, 0.8), so its
    # matte is -0.615. Clip Black raises it to 0, and the default Soft Color replace colour must not be added
    # for the part of the raise below 0: transparent black, with Screen Subtraction (the screen subtraction
    # leaves 0; the whole raise got the Soft Color, a colour at alpha 0) and without it (the premultiplication
    # by max(alpha, 0) gives 0).
    "PIK no clamp negative matte|net.sf.openfx.PIK|general|float|mean=0,0,0,0+tol=0.0005||-i Fg=solid:0.1,0.2,1.2,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 clampAlpha=0 rgbal=0"
    "PIK no screen subtraction no clamp negative matte|net.sf.openfx.PIK|general|float|mean=0,0,0,0+tol=0.0005||-i Fg=solid:0.1,0.2,1.2,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 ss=0 clampAlpha=0 rgbal=0"
    "PIK 1 no clamp negative matte|net.sf.openfx.PIK|general|float|mean=0,0,0,0+tol=0.0005||-m 1 -i Fg=solid:0.1,0.2,1.2,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 clampAlpha=0 rgbal=0"
    "PIK 1 no screen subtraction no clamp negative matte|net.sf.openfx.PIK|general|float|mean=0,0,0,0+tol=0.0005||-m 1 -i Fg=solid:0.1,0.2,1.2,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 ss=0 clampAlpha=0 rgbal=0"

    # PIK (version 2 unless -m): the Colorspace (1: Rec. 2020, 2: ACES AP0, 3: ACES AP1) also
    # gives the luminance of the Soft Color screen and inside replace colors, and the conversion of
    # Bg for Use Bg Luminance/Chroma; version 1 always used Rec. 709 there, and is kept so that old
    # projects render the same. A partial key (Clip Black/White), a colored alpha bias and replace
    # colors, and an inside mask.
    "PIK 1 AP0 soft colors|net.sf.openfx.PIK|general|float|mean=0.3371,0.2247,1.0113,0.5||-m 1 -i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=solid:0.15,0.65,0.2,1 -i Bg=none screenType=0 -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenClipMin=0.1 screenClipMax=0.6 colorspace=2 alphaBias=0.2,0.8,0.3 screenReplaceColor=0.8,0.3,0.2 insideReplaceColor=0.3,0.2,0.9"
    "PIK AP0 soft colors|net.sf.openfx.PIK|general|float|mean=0.4982,0.3321,1.4946,0.5||-i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=solid:0.15,0.65,0.2,1 -i Bg=none screenType=0 -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenClipMin=0.1 screenClipMax=0.6 colorspace=2 alphaBias=0.2,0.8,0.3 screenReplaceColor=0.8,0.3,0.2 insideReplaceColor=0.3,0.2,0.9 rgbal=0"

    # the same with screenType=2 (Pick) and Rec. 2020
    "PIK 1 Rec.2020 soft colors|net.sf.openfx.PIK|general|float|mean=0.2435,0.2943,0.1309,0.52||-m 1 -i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=none -i Bg=none -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenType=2 color=0.1,0.9,0.15 screenClipMin=0.1 screenClipMax=0.6 colorspace=1 alphaBias=0.2,0.8,0.3 screenReplaceColor=0.8,0.3,0.2 insideReplaceColor=0.3,0.2,0.9"
    "PIK Rec.2020 soft colors|net.sf.openfx.PIK|general|float|mean=0.3535,0.3967,0.7347,0.76||-i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=none -i Bg=none -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenType=2 color=0.1,0.9,0.15 screenClipMin=0.1 screenClipMax=0.6 colorspace=1 alphaBias=0.2,0.8,0.3 screenReplaceColor=0.8,0.3,0.2 insideReplaceColor=0.3,0.2,0.9 rgbal=0"

    # Rec. 709, and neutral (gray) replace colors
    "PIK Rec.709 soft colors|net.sf.openfx.PIK|general|float|mean=0.3696,0.4045,0.7555,0.76||-i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=none -i Bg=none -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenType=2 color=0.1,0.9,0.15 screenClipMin=0.1 screenClipMax=0.6 colorspace=0 alphaBias=0.2,0.8,0.3 screenReplaceColor=0.8,0.3,0.2 insideReplaceColor=0.3,0.2,0.9 rgbal=0"
    "PIK AP0 gray soft colors|net.sf.openfx.PIK|general|float|mean=0.2879,0.2959,0.3038,0.5613||-i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=none -i Bg=none -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenType=2 color=0.1,0.9,0.15 screenClipMin=0.1 screenClipMax=0.6 colorspace=2 alphaBias=0.5,0.5,0.5 screenReplaceColor=0.7,0.7,0.7 insideReplaceColor=0.4,0.4,0.4 rgbal=0"

    # ACES AP0: bluish replace colors have a tiny or negative AP0 luminance (0,0.1,1: 6.7e-4;
    # 0,0.099,1 and 0,0,1: negative), which gave huge or negated colors (means of 14.5 and -219):
    # they are normalized with their Rec. 709 luminance, as in version 1
    "PIK AP0 bluish soft colors|net.sf.openfx.PIK|general|float|mean=0.0318,0.2171,1.8393,0.5613||-i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=none -i Bg=none -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenType=2 color=0.1,0.9,0.15 screenClipMin=0.1 screenClipMax=0.6 colorspace=2 screenReplaceColor=0,0.1,1 insideReplaceColor=0,0.099,1 rgbal=0"
    "PIK AP0 blue soft colors|net.sf.openfx.PIK|general|float|mean=0.0318,0.0397,3.5967,0.5613||-i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=none -i Bg=none -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenType=2 color=0.1,0.9,0.15 screenClipMin=0.1 screenClipMax=0.6 colorspace=2 screenReplaceColor=0,0,1 insideReplaceColor=0,0,1 rgbal=0"

    # Use Bg Luminance and Chroma: version 2 converts Bg with the Colorspace too (version 1:
    # always Rec. 709)
    "PIK 1 Rec.2020 Bg lum/chroma|net.sf.openfx.PIK|general|float|mean=0.4303,0.392,0.2097,0.52||-m 1 -i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=none -i Bg=solid:0.6,0.3,0.2,1 -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenType=2 color=0.1,0.9,0.15 screenClipMin=0.1 screenClipMax=0.6 colorspace=1 ubl=1 ubc=1 alphaBias=0.2,0.8,0.3 screenReplaceColor=0.8,0.3,0.2 insideReplaceColor=0.3,0.2,0.9"
    "PIK Rec.2020 Bg lum/chroma|net.sf.openfx.PIK|general|float|mean=0.553,0.4659,0.7157,0.76||-i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=none -i Bg=solid:0.6,0.3,0.2,1 -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenType=2 color=0.1,0.9,0.15 screenClipMin=0.1 screenClipMax=0.6 colorspace=1 ubl=1 ubc=1 alphaBias=0.2,0.8,0.3 screenReplaceColor=0.8,0.3,0.2 insideReplaceColor=0.3,0.2,0.9 rgbal=0"
    "PIK Rec.709 Bg lum/chroma|net.sf.openfx.PIK|general|float|mean=0.5788,0.4756,0.7288,0.76||-i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=none -i Bg=solid:0.6,0.3,0.2,1 -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenType=2 color=0.1,0.9,0.15 screenClipMin=0.1 screenClipMax=0.6 colorspace=0 ubl=1 ubc=1 alphaBias=0.2,0.8,0.3 screenReplaceColor=0.8,0.3,0.2 insideReplaceColor=0.3,0.2,0.9 rgbal=0"

    # show=2 (Clean Plate) with a Pick screen: the screen color divided by the alpha bias, which
    # is always normalized with Rec. 709, so that all versions and colorspaces give the same output
    # Clean Plate with C disconnected and a screen type other than Pick: transparent black (#328)
    "PIK clean plate C disconnected|net.sf.openfx.PIK|general|float|notidentity+mean=0,0,0,0||-i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=1 show=2"
    "PIK 1 clean plate C disconnected|net.sf.openfx.PIK|general|float|notidentity+mean=0,0,0,0||-m 1 -i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=1 show=2"
    "PIK 1 AP1 clean plate|net.sf.openfx.PIK|general|float|mean=0.3182,0.7158,0.3182,1||-m 1 -i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.9,0.15 colorspace=3 alphaBias=0.2,0.8,0.3 show=2"
    "PIK AP1 clean plate|net.sf.openfx.PIK|general|float|mean=0.3182,0.7158,0.3182,1||-i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.9,0.15 colorspace=3 alphaBias=0.2,0.8,0.3 show=2 rgbal=0"
)
# PIK, one case per stage, for .github/tools/crc-compare.sh, as DenoiseSharpen above: the output modes,
# the screen types, the key options (weights, biases, Autolevels, Luminance Match), the screen matte clip
# and its replace methods, the inside and outside masks, the inside replace methods, Source Alpha,
# Screen Subtraction, Clamp, No Key, Use Bg Luminance and Chroma, version 1, an RGB Fg, and the filter
# context. On pikfg.pfm (a reddish disc on a blue screen), pikc.pfm (its clean plate) and pikbg.pfm;
# the checks are comps=RGBA, and the mean of a few cases (CHECK, the fourth field).
_pik_in="Fg=file:pikfg.pfm+pikfg.alpha.pfm PFg=none C=file:pikc.pfm Bg=file:pikbg.pfm InM=none OutM=none"
_pik_masks="-i InM=file:pikc.pfm+pikfg.alpha.pfm -i OutM=file:mergea.pfm+mergem.alpha.pfm"
_pik_clip="screenClipMin=0.2 screenClipMax=0.8"
while IFS='|' read -r _name _ctx _d _check _args; do
    _in=$_pik_in
    [ "$_ctx" = general ] || _in=${_in/Fg=/Source=}
    tests+=("PIK stages $_name|net.sf.openfx.PIK|$_ctx|$_d|comps=RGBA${_check:++$_check}||$(_stage_inputs "$_in" "--frames 0 $_args")")
done << EOF
premultiplied|general|short float|mean=0.122,0.0565,0.0505,0.166+tol=0.002|
source|general|short float||show=0
source alpha|general|short float|mean=0.5,0.5,0.5,1+tol=0.002|show=1
source alpha RGB Fg|general|float|mean=1,1,1,1|--components rgba,rgb,alpha -i Fg=file:pikfg.pfm#rgb show=1
clean plate pick|general|short float|mean=0.1,0.25,0.75,1+tol=0.002|show=2 screenType=2 color=0.1,0.25,0.75
clean plate C disconnected|general|float|mean=0,0,0,0|-i C=none show=2
screen matte|general|float|mean=0.166,0.166,0.166,1+tol=0.002|show=3 $_pik_clip
inside mask|general|short float|mean=0.5,0.5,0.5,1+tol=0.002|show=4 $_pik_masks
outside mask|general|short float|mean=0.25,0.25,0.25,0.5+tol=0.002|show=5 $_pik_masks
inside mask disconnected|general|float|mean=0,0,0,0|show=4
outside mask disconnected|general|float|mean=0,0,0,0|show=5
combined matte|general|float||show=6 $_pik_masks $_pik_clip
status|general|float||show=7 $_pik_masks $_pik_clip
intermediate|general|float||show=8 $_pik_masks
unpremultiplied|general|float||show=10 $_pik_masks $_pik_clip
composite|general|float|mean=0.296,0.216,0.17,1+tol=0.002|show=11 $_pik_masks
composite Bg alpha|general|float|mean=0.371,0.223,0.134,0.582+tol=0.002|show=11 -i Bg=file:pikbg.pfm+pikfg.alpha.pfm
composite Bg luminance|general|float|mean=0.372,0.223,0.134,1+tol=0.002|show=11 ubl=1
composite Bg smaller than Fg|general|float|mean=0.206,0.113,0.0787,0.587+tol=0.002|show=11 -i Bg=file:pikbghalf.pfm
composite Bg larger than Fg|general|float|bounds=0,0,128,48+mean=0.51,0.328,0.175,1+tol=0.002|show=11 -i Bg=file:pikbgwide.pfm
green screen|general|float||screenType=0 redWeight=0.8 blueGreenWeight=0.2
pick|general|float||screenType=2 color=0.1,0.25,0.75
biases|general|float||alphaBias=0.4,0.5,0.6 despillBiasIsAlphaBias=0 despillBias=0.6,0.5,0.4
autolevels|general|float||autolevels=1
autolevels overrides|general|float||autolevels=1 cyan=1 magenta=1
luminance match|general|float||lmEnable=1 level=0.8 llEnable=1 luma=0.3
screen replace source|general|float||$_pik_clip screenReplace=1
screen replace hard color|general|float||$_pik_clip screenReplace=2 screenReplaceColor=0.9,0.5,0.1
screen replace soft color|general|short float||$_pik_clip screenReplace=3 screenReplaceColor=0.9,0.5,0.1
inside replace source|general|float||$_pik_masks insideReplace=1
inside replace hard color|general|float||$_pik_masks insideReplace=2 insideReplaceColor=0.2,0.9,0.3
inside replace soft color|general|float||$_pik_masks insideReplace=3 insideReplaceColor=0.2,0.9,0.3
source alpha add to inside mask|general|float||sourceAlphaHandling=1
no screen subtraction|general|float|mean=0.163,0.129,0.128,0.453+tol=0.002|ss=0 $_pik_masks $_pik_clip
no clamp|general|float||clampAlpha=0 rgbal=0
no key|general|float||noKey=1 $_pik_masks
Bg luminance and chroma|general|float||ubl=1 ubc=1
Bg chroma Rec.2020|general|float||ubc=1 colorspace=1
PFg|general|float||-i PFg=file:pikbg.pfm
C smaller than Fg|general|float|mean=0.183,0.16,0.36,0.579+tol=0.002|-i C=file:pikchalf.pfm
C smaller than Fg tile|general|float|tile|-i C=file:pikchalf.pfm --window 36,8,60,40
version 1|general|float||-m 1 $_pik_masks $_pik_clip ubl=1
RGB Fg|general|short float|mean=0.246,0.265,0.675,1+tol=0.002|--components rgba,rgb,alpha -i Fg=file:pikfg.pfm#rgb show=0
filter context|filter|float||show=9
EOF
unset _pik_in _pik_masks _pik_clip _name _ctx _d _check _args _in
