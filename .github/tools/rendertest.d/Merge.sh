# shellcheck shell=bash
# The renders of Merge, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    "Merge over solid|net.sf.openfx.MergePlugin|filter|*|mean=0.5,0,0.5,1||-i A=solid:0.5,0,0,0.5 -i Source=solid:0,0,1,1 -i Mask=none"
    "Merge over checker|net.sf.openfx.MergePlugin|filter|*|nonconst+changed:A+changed:Source||-i A=checker:16 -i Source=ramp -i Mask=none"

    # Merge 3 (#277) matches the tests/nuke reference (MergeV3 in Merge.cpp); Merge 2 (and 1) keep their results.
    # Alpha masking, multiply, A (0.4, a 0.5) and B (0.3, b 0.6): A(1-b) + B(1-a) + AB = 0.16 + 0.15 + 0.12 = 0.43,
    # alpha a+b-ab = 0.8 (Merge 2: AB = 0.12); B transparent: A, unchanged (Merge 2: 0)
    # Merge 1 and 2 on Alpha-only images: B's R checkbox controls the alpha; with it unchecked, A over B
    # is A's alpha, 0.5 (#328). Merge 3 uses B's A checkbox.
    "Merge 2 Alpha-only B R off|net.sf.openfx.MergePlugin|filter|float|notidentity+comps=Alpha+mean=0.5||-m 2 -i A=solid:0.4,0.4,0.4,0.5#alpha -i Source=solid:0.3,0.3,0.3,0.6#alpha BChannelsR=0 -i Mask=none --frames 0"
    "Merge 1 Alpha-only B R off|net.sf.openfx.MergePlugin|filter|float|notidentity+comps=Alpha+mean=0.5||-m 1 -i A=solid:0.4,0.4,0.4,0.5#alpha -i Source=solid:0.3,0.3,0.3,0.6#alpha BChannelsR=0 -i Mask=none --frames 0"

    # A disconnected, Alpha-only: Merge 2 uses B's R checkbox for the alpha (off: 0); Merge 3 its A checkbox (B)
    "Merge 2 Alpha-only A disconnected B R off|net.sf.openfx.MergePlugin|filter|float|notidentity+comps=Alpha+mean=0||-m 2 -i A=none -i Source=solid:0.3,0.3,0.3,0.6#alpha BChannelsR=0 -i Mask=none --frames 0"
    "Merge Alpha-only A disconnected B R off|net.sf.openfx.MergePlugin|filter|float|identity+comps=Alpha+mean=0.6||-i A=none -i Source=solid:0.3,0.3,0.3,0.6#alpha BChannelsR=0 -i Mask=none --frames 0"
    "Merge Alpha-only B R off|net.sf.openfx.MergePlugin|filter|float|notidentity+comps=Alpha+mean=0.8||-i A=solid:0.4,0.4,0.4,0.5#alpha -i Source=solid:0.3,0.3,0.3,0.6#alpha BChannelsR=0 -i Mask=none --frames 0"

    # Regression (SupportExt #253, fixed in #267): an HSL mode on Alpha-only images gives the alpha
    # union a + b - ab (before: the colour formula, a + b - 2ab, here 0.498 in byte, 0.5 in float)
    # https://github.com/NatronGitHub/openfx-supportext/pull/267
    "Merge hue Alpha-only|net.sf.openfx.MergePlugin|filter|*|notidentity+comps=Alpha+mean=0.8||-i A=solid:0.4,0.4,0.4,0.5#alpha -i Source=solid:0.3,0.3,0.3,0.6#alpha operation=hue -i Mask=none --frames 0"
    "Merge alpha masking multiply|net.sf.openfx.MergePlugin|filter|float|mean=0.43,0.43,0.43,0.8||-i A=solid:0.4,0.4,0.4,0.5 -i Source=solid:0.3,0.3,0.3,0.6 operation=multiply screenAlpha=1 -i Mask=none --frames 0"
    "Merge 2 alpha masking multiply|net.sf.openfx.MergePlugin|filter|float|mean=0.12,0.12,0.12,0.8||-m 2 -i A=solid:0.4,0.4,0.4,0.5 -i Source=solid:0.3,0.3,0.3,0.6 operation=multiply screenAlpha=1 -i Mask=none --frames 0"
    "Merge 1 alpha masking multiply|net.sf.openfx.MergePlugin|filter|float|mean=0.12,0.12,0.12,0.8||-m 1 -i A=solid:0.4,0.4,0.4,0.5 -i Source=solid:0.3,0.3,0.3,0.6 operation=multiply screenAlpha=1 -i Mask=none --frames 0"
    "Merge alpha masking multiply, B transparent|net.sf.openfx.MergePlugin|filter|float|mean=0.4,0.4,0.4,0.5||-i A=solid:0.4,0.4,0.4,0.5 -i Source=solid:0,0,0,0 operation=multiply screenAlpha=1 -i Mask=none --frames 0"

    # overlay, the same inputs: A(1-b) + B(1-a) + T, with T = ab - 2(a-A)(b-B) = 0.3 - 2 x 0.1 x 0.3 = 0.24 (2B = b):
    # 0.16 + 0.15 + 0.24 = 0.55 (Merge 2: overlay(0.4, 0.3) = 2AB = 0.24), alpha 0.8
    "Merge alpha masking overlay|net.sf.openfx.MergePlugin|filter|float|mean=0.55,0.55,0.55,0.8||-i A=solid:0.4,0.4,0.4,0.5 -i Source=solid:0.3,0.3,0.3,0.6 operation=overlay screenAlpha=1 -i Mask=none --frames 0"
    "Merge 2 alpha masking overlay|net.sf.openfx.MergePlugin|filter|float|mean=0.24,0.24,0.24,0.8||-m 2 -i A=solid:0.4,0.4,0.4,0.5 -i Source=solid:0.3,0.3,0.3,0.6 operation=overlay screenAlpha=1 -i Mask=none --frames 0"
    "Merge 2 alpha masking multiply, B transparent|net.sf.openfx.MergePlugin|filter|float|mean=0,0,0,0.5||-m 2 -i A=solid:0.4,0.4,0.4,0.5 -i Source=solid:0,0,0,0 operation=multiply screenAlpha=1 -i Mask=none --frames 0"

    # over, a = 1.44 clamped to 1 in "A+B(1-a)": A (0.5), and alpha 1.44 (Merge 2: 0.5 + 0.25(1 - 1.44) = 0.39, alpha 1)
    "Merge over alpha above 1|net.sf.openfx.MergePlugin|filter|float|mean=0.5,0.5,0.5,1.44||-i A=solid:0.5,0.5,0.5,1.44 -i Source=solid:0.25,0.25,0.25,1 -i Mask=none --frames 0"
    "Merge 2 over alpha above 1|net.sf.openfx.MergePlugin|filter|float|mean=0.39,0.39,0.39,1||-m 2 -i A=solid:0.5,0.5,0.5,1.44 -i Source=solid:0.25,0.25,0.25,1 -i Mask=none --frames 0"
    "Merge 1 over alpha above 1|net.sf.openfx.MergePlugin|filter|float|mean=0.39,0.39,0.39,1||-m 1 -i A=solid:0.5,0.5,0.5,1.44 -i Source=solid:0.25,0.25,0.25,1 -i Mask=none --frames 0"

    # divide, "A/B if B>0, otherwise A": B = 0 gives A (Merge 2: 0); alpha 1/1
    "Merge divide by 0|net.sf.openfx.MergePlugin|filter|float|mean=0.5,0.5,0.5,1||-i A=solid:0.5,0.5,0.5,1 -i Source=solid:0,0,0,1 operation=divide -i Mask=none --frames 0"
    "Merge 2 divide by 0|net.sf.openfx.MergePlugin|filter|float|mean=0,0,0,1||-m 2 -i A=solid:0.5,0.5,0.5,1 -i Source=solid:0,0,0,1 operation=divide -i Mask=none --frames 0"
    "Merge 1 divide by 0|net.sf.openfx.MergePlugin|filter|float|mean=0,0,0,1||-m 1 -i A=solid:0.5,0.5,0.5,1 -i Source=solid:0,0,0,1 operation=divide -i Mask=none --frames 0"

    # soft-light, 2AB+BB(1-AB) if AB<1, otherwise 2AB: A = B = 0.5 gives 0.5 + 0.25 x 0.75 = 0.6875, alpha (AB = 1) 2
    # (Merge 2, W3C: 0.5, alpha 1)
    "Merge soft-light|net.sf.openfx.MergePlugin|filter|float|mean=0.6875,0.6875,0.6875,2||-i A=solid:0.5,0.5,0.5,1 -i Source=solid:0.5,0.5,0.5,1 operation=soft-light -i Mask=none --frames 0"
    "Merge 2 soft-light|net.sf.openfx.MergePlugin|filter|float|mean=0.5,0.5,0.5,1||-m 2 -i A=solid:0.5,0.5,0.5,1 -i Source=solid:0.5,0.5,0.5,1 operation=soft-light -i Mask=none --frames 0"
    "Merge 1 soft-light|net.sf.openfx.MergePlugin|filter|float|mean=0.5,0.5,0.5,1||-m 1 -i A=solid:0.5,0.5,0.5,1 -i Source=solid:0.5,0.5,0.5,1 operation=soft-light -i Mask=none --frames 0"

    # outside [0, 1]: screen A+B-AB if 0<A<1 and 0<B<1, otherwise max(A,B), A 2, B 0.5: 2 (Merge 2: 1.5);
    # hard-light 1-2(1-A)(1-B) (2A >= 1) with A,B <= 1, A 0.75, B 1.5: 1 (Merge 2: screen(2A-1, B) = 1.25), alpha 1;
    # overlay, the same with A and B swapped, A = B = 1.5: 1 (Merge 2: max(2B-1, A) = 2);
    # geometric 2AB/(A+B) if A,B>0, otherwise 0, A 1, B -0.5: 0 (Merge 2: -2); color-dodge 1 if A>=1, A 1.5,
    # B 0.5: 1 (Merge 2: A); color-burn 0 if A<=0, A -0.5, B 0.5: 0 (Merge 2: A); exclusion A+B-2AB if A,B>=0,
    # otherwise A+B, A -0.5, B 0.5: 0 (Merge 2: A+B-2AB = 0.5), alpha 1+1-2 = 0
    "Merge screen above 1|net.sf.openfx.MergePlugin|filter|float|mean=2,2,2,1||-i A=solid:2,2,2,1 -i Source=solid:0.5,0.5,0.5,1 operation=screen -i Mask=none --frames 0"
    "Merge 2 screen above 1|net.sf.openfx.MergePlugin|filter|float|mean=1.5,1.5,1.5,1||-m 2 -i A=solid:2,2,2,1 -i Source=solid:0.5,0.5,0.5,1 operation=screen -i Mask=none --frames 0"
    "Merge hard-light above 1|net.sf.openfx.MergePlugin|filter|float|mean=1,1,1,1||-i A=solid:0.75,0.75,0.75,1 -i Source=solid:1.5,1.5,1.5,1 operation=hard-light -i Mask=none --frames 0"
    "Merge overlay above 1|net.sf.openfx.MergePlugin|filter|float|mean=1,1,1,1||-i A=solid:1.5,1.5,1.5,1 -i Source=solid:1.5,1.5,1.5,1 operation=overlay -i Mask=none --frames 0"
    "Merge geometric negative|net.sf.openfx.MergePlugin|filter|float|mean=0,0,0,1||-i A=solid:1,1,1,1 -i Source=solid:-0.5,-0.5,-0.5,1 operation=geometric -i Mask=none --frames 0"
    "Merge color-dodge above 1|net.sf.openfx.MergePlugin|filter|float|mean=1,1,1,1||-i A=solid:1.5,1.5,1.5,1 -i Source=solid:0.5,0.5,0.5,1 operation=color-dodge -i Mask=none --frames 0"
    "Merge color-burn negative|net.sf.openfx.MergePlugin|filter|float|mean=0,0,0,1||-i A=solid:-0.5,-0.5,-0.5,1 -i Source=solid:0.5,0.5,0.5,1 operation=color-burn -i Mask=none --frames 0"
    "Merge exclusion negative|net.sf.openfx.MergePlugin|filter|float|mean=0,0,0,0||-i A=solid:-0.5,-0.5,-0.5,1 -i Source=solid:0.5,0.5,0.5,1 operation=exclusion -i Mask=none --frames 0"
    "Merge 2 exclusion negative|net.sf.openfx.MergePlugin|filter|float|mean=0.5,0.5,0.5,0||-m 2 -i A=solid:-0.5,-0.5,-0.5,1 -i Source=solid:0.5,0.5,0.5,1 operation=exclusion -i Mask=none --frames 0"
    "Merge 2 hard-light above 1|net.sf.openfx.MergePlugin|filter|float|mean=1.25,1.25,1.25,1||-m 2 -i A=solid:0.75,0.75,0.75,1 -i Source=solid:1.5,1.5,1.5,1 operation=hard-light -i Mask=none --frames 0"
    "Merge 2 overlay above 1|net.sf.openfx.MergePlugin|filter|float|mean=2,2,2,1||-m 2 -i A=solid:1.5,1.5,1.5,1 -i Source=solid:1.5,1.5,1.5,1 operation=overlay -i Mask=none --frames 0"
    "Merge 2 geometric negative|net.sf.openfx.MergePlugin|filter|float|mean=-2,-2,-2,1||-m 2 -i A=solid:1,1,1,1 -i Source=solid:-0.5,-0.5,-0.5,1 operation=geometric -i Mask=none --frames 0"
    "Merge 2 color-dodge above 1|net.sf.openfx.MergePlugin|filter|float|mean=1.5,1.5,1.5,1||-m 2 -i A=solid:1.5,1.5,1.5,1 -i Source=solid:0.5,0.5,0.5,1 operation=color-dodge -i Mask=none --frames 0"
    "Merge 2 color-burn negative|net.sf.openfx.MergePlugin|filter|float|mean=-0.5,-0.5,-0.5,1||-m 2 -i A=solid:-0.5,-0.5,-0.5,1 -i Source=solid:0.5,0.5,0.5,1 operation=color-burn -i Mask=none --frames 0"
    "Merge 1 screen above 1|net.sf.openfx.MergePlugin|filter|float|mean=1.5,1.5,1.5,1||-m 1 -i A=solid:2,2,2,1 -i Source=solid:0.5,0.5,0.5,1 operation=screen -i Mask=none --frames 0"
    "Merge 1 hard-light above 1|net.sf.openfx.MergePlugin|filter|float|mean=1.25,1.25,1.25,1||-m 1 -i A=solid:0.75,0.75,0.75,1 -i Source=solid:1.5,1.5,1.5,1 operation=hard-light -i Mask=none --frames 0"
    "Merge 1 overlay above 1|net.sf.openfx.MergePlugin|filter|float|mean=2,2,2,1||-m 1 -i A=solid:1.5,1.5,1.5,1 -i Source=solid:1.5,1.5,1.5,1 operation=overlay -i Mask=none --frames 0"
    "Merge 1 geometric negative|net.sf.openfx.MergePlugin|filter|float|mean=-2,-2,-2,1||-m 1 -i A=solid:1,1,1,1 -i Source=solid:-0.5,-0.5,-0.5,1 operation=geometric -i Mask=none --frames 0"
    "Merge 1 color-dodge above 1|net.sf.openfx.MergePlugin|filter|float|mean=1.5,1.5,1.5,1||-m 1 -i A=solid:1.5,1.5,1.5,1 -i Source=solid:0.5,0.5,0.5,1 operation=color-dodge -i Mask=none --frames 0"
    "Merge 1 color-burn negative|net.sf.openfx.MergePlugin|filter|float|mean=-0.5,-0.5,-0.5,1||-m 1 -i A=solid:-0.5,-0.5,-0.5,1 -i Source=solid:0.5,0.5,0.5,1 operation=color-burn -i Mask=none --frames 0"
    "Merge tile|net.sf.openfx.MergePlugin|filter|float|nonconst+tile||-i A=checker:16 -i Source=ramp -i Mask=none --frames 0 --window 50,60,250,200"
    # A Mix below 0 renders as Mix 0 (eMixClamp): the output is all of B (autocrop.pfm: 1/6 white), an identity, whatever
    # the bounding box (A alone would crop it)
    "Merge bbox A, Mix -0.5|net.sf.openfx.MergePlugin|filter|*|identity+mean=0.1667,0.1667,0.1667,1||-i A=file:autocrop.pfm@100,50 -i Source=file:autocrop.pfm bbox=2 mix=-0.5 -i Mask=none --frames 0"

    # Merge "Range From" (#277): in the general context, Merge 3 passes B's frame range by default, or
    # A's (hostDemo's inputs all have the frames 0 to 25, so this only checks which input is used, by
    # disconnecting the other); the host default if that input is disconnected, in the filter context,
    # and in Merge 2 (no parameter: Natron 2.5 projects keep their frame range)
    "Merge range from B|net.sf.openfx.MergePlugin|general|float|timedomain=0,25||-i A=none -i B=ramp -i Mask=none --frames 0"
    # the time domain (Natron#3010): Range From's input, else the union of the connected inputs (hostDemo gives
    # every connected input the frames 0-25; the Mask never counts), and the host's default (not trapped) with no input
    # connected
    "Merge range from B, no B|net.sf.openfx.MergePlugin|general|float|timedomain=0,25||-i A=checker:16 -i B=none -i Mask=none --frames 0"
    "Merge range from A|net.sf.openfx.MergePlugin|general|float|timedomain=0,25||-i A=checker:16 -i B=none -i Mask=none rangeFrom=A --frames 0"
    "Merge range from A, no A|net.sf.openfx.MergePlugin|general|float|timedomain=0,25||-i A=none -i B=ramp -i Mask=none rangeFrom=A --frames 0"
    "Merge range, filter context (host default: getTimeDomain is general context only)|net.sf.openfx.MergePlugin|filter|float|timedomain=default||-i A=checker:16 -i Source=ramp -i Mask=none --frames 0"
    "Merge range, Mask only|net.sf.openfx.MergePlugin|general|float|timedomain=default||-i A=none -i B=none -i Mask=ramp --frames 0"
    "Merge range, no input|net.sf.openfx.MergePlugin|general|float|timedomain=default||-i A=none -i B=none -i Mask=none --frames 0"
    "Merge 2 range, connected inputs|net.sf.openfx.MergePlugin|general|float|timedomain=0,25||-m 2 -i A=checker:16 -i B=none -i Mask=none --frames 0"
    "Merge 2 range, no input|net.sf.openfx.MergePlugin|general|float|timedomain=default||-m 2 -i A=none -i B=none -i Mask=none --frames 0"
    "Merge 1 range, connected inputs|net.sf.openfx.MergePlugin|general|float|timedomain=0,25||-m 1 -i A=none -i B=ramp -i Mask=none --frames 0"

    # Merge in the general context (#487): Alpha inputs alone give an Alpha Output (A over B, alpha 0.5 +
    # 0.6 x 0.5 = 0.8)
    "Merge general Alpha inputs|net.sf.openfx.MergePlugin|general|float|comps=Alpha+mean=0.8||-i A=solid:0.4,0.4,0.4,0.5#alpha -i B=solid:0.3,0.3,0.3,0.6#alpha -i Mask=none --frames 0"
    # Issue #627: the A inputs (and B in the general context) keep their own components, and an Alpha input is
    # (0, 0, 0, a) whatever the host's conversion of Alpha to RGBA (hostDemo's is (a, a, a, a)): over gives
    # B (1 - a) = 0.15 (it was 0.65 with A mapped to RGBA by the host) and A = 0.4 (it was 0.7); an Alpha B is
    # rendered, not passed through (an identity would give the host's conversion). From Merge 3 only: Merge 1 and 2
    # keep asking the host to map the inputs, whose conversion Natron 2.5 projects rely on (0.65 on hostDemo)
    "Merge general Alpha A, RGBA B|net.sf.openfx.MergePlugin|general|*|comps=RGBA+mean=0.15,0.15,0.15,0.8||-i A=solid:0.4,0.4,0.4,0.5#alpha -i B=solid:0.3,0.3,0.3,0.6 -i Mask=none --frames 0"
    "Merge filter Alpha A, RGBA Source|net.sf.openfx.MergePlugin|filter|*|comps=RGBA+mean=0.15,0.15,0.15,0.8||-i A=solid:0.4,0.4,0.4,0.5#alpha -i Source=solid:0.3,0.3,0.3,0.6 -i Mask=none --frames 0"
    "Merge general RGBA A, Alpha B|net.sf.openfx.MergePlugin|general|*|notidentity+comps=RGBA+mean=0.4,0.4,0.4,0.8||-i A=solid:0.4,0.4,0.4,0.5 -i B=solid:0.3,0.3,0.3,0.6#alpha -i Mask=none --frames 0"
    "Merge general Alpha B, Mix 0|net.sf.openfx.MergePlugin|general|*|notidentity+comps=RGBA+mean=0,0,0,0.6||-i A=solid:0.4,0.4,0.4,0.5 -i B=solid:0.3,0.3,0.3,0.6#alpha -i Mask=none mix=0 --frames 0"
    "Merge 2 general Alpha A, RGBA B (host's conversion)|net.sf.openfx.MergePlugin|general|*|comps=RGBA+mean=0.65,0.65,0.65,0.8||-m 2 -i A=solid:0.4,0.4,0.4,0.5#alpha -i B=solid:0.3,0.3,0.3,0.6 -i Mask=none --frames 0"
    "Merge 2 filter Alpha A, RGBA Source (host's conversion)|net.sf.openfx.MergePlugin|filter|*|comps=RGBA+mean=0.65,0.65,0.65,0.8||-m 2 -i A=solid:0.4,0.4,0.4,0.5#alpha -i Source=solid:0.3,0.3,0.3,0.6 -i Mask=none --frames 0"
    # A host that ignores the components that Merge requests for the inputs (--keep-components=inputs): Merge
    # reads them in the Output's (#487). Merge 3 now requests their own components, so these give the same as the
    # cases above, but they still cover such hosts (and Merge 1 and 2 on them). An unmapped Alpha input is
    # (0, 0, 0, a): an Alpha A over an RGBA B is 0 + 0.3 x 0.5 = 0.15, alpha 0.8; an RGBA A over an Alpha B is
    # 0.4 + 0 x 0.5 = 0.4, alpha 0.8. An unmapped RGB B is opaque: 0.4 + 0.3 x 0.5 = 0.55, alpha 1. In the filter
    # context, the Output has the Source's components (Alpha), and an unmapped RGBA A gives its alpha:
    # 0.5 + 0.6 x 0.5 = 0.8.
    "Merge general unmapped Alpha A, RGBA B|net.sf.openfx.MergePlugin|general|*|comps=RGBA+mean=0.15,0.15,0.15,0.8||--keep-components=inputs -i A=solid:0.4,0.4,0.4,0.5#alpha -i B=solid:0.3,0.3,0.3,0.6 -i Mask=none --frames 0"
    "Merge general RGBA A, unmapped Alpha B|net.sf.openfx.MergePlugin|general|*|comps=RGBA+mean=0.4,0.4,0.4,0.8||--keep-components=inputs -i A=solid:0.4,0.4,0.4,0.5 -i B=solid:0.3,0.3,0.3,0.6#alpha -i Mask=none --frames 0"
    "Merge general RGBA A, unmapped RGB B|net.sf.openfx.MergePlugin|general|*|comps=RGBA+mean=0.55,0.55,0.55,1||--keep-components=inputs -i A=solid:0.4,0.4,0.4,0.5 -i B=solid:0.3,0.3,0.3,0.6#rgb -i Mask=none --frames 0"
    "Merge filter unmapped RGBA A, Alpha Source|net.sf.openfx.MergePlugin|filter|*|comps=Alpha+mean=0.8||--keep-components=inputs -i A=solid:0.4,0.4,0.4,0.5 -i Source=solid:0.3,0.3,0.3,0.6#alpha -i Mask=none --frames 0"

    # Without a mask, the merged pixel is the output only at Mix 1 with every output channel checked: over (A 0.4, a
    # 0.5; B 0.3, b 0.6) is A + B(1-a) = 0.55, alpha 0.8; at Mix 0.5 with B: 0.425, alpha 0.7; with Output R off,
    # R is B's, 0.3. plus (A 0.9, a 0.5; B 0.6, b 0.6) at Mix 0.5: 0.5 x 1.5 + 0.5 x 0.6 = 1.05 (byte: clamped to
    # 1), alpha 0.5 x 1.1 + 0.5 x 0.6 = 0.85
    "Merge over, no mask, Mix 0.5|net.sf.openfx.MergePlugin|filter|*|mean=0.425,0.425,0.425,0.7||-i A=solid:0.4,0.4,0.4,0.5 -i Source=solid:0.3,0.3,0.3,0.6 -i Mask=none mix=0.5 --frames 0"
    "Merge over, no mask, Output R off|net.sf.openfx.MergePlugin|filter|*|mean=0.3,0.55,0.55,0.8||-i A=solid:0.4,0.4,0.4,0.5 -i Source=solid:0.3,0.3,0.3,0.6 -i Mask=none OutputChannelsR=0 --frames 0"
    # every Output channel unchecked: an identity, B, whether the host sends the colour plane (hostDemo) or no
    # plane (an OFX 1.4 host, without the image-plane extension: hostDemo --ofx14, issue #741)
    "Merge over, no mask, no Output channel|net.sf.openfx.MergePlugin|filter|*|identity+mean=0.3,0.3,0.3,0.6||-i A=solid:0.4,0.4,0.4,0.5 -i Source=solid:0.3,0.3,0.3,0.6 -i Mask=none OutputChannelsR=0 OutputChannelsG=0 OutputChannelsB=0 OutputChannelsA=0 --frames 0"
    "Merge over, no mask, no Output channel, OFX 1.4 host|net.sf.openfx.MergePlugin|filter|*|identity+mean=0.3,0.3,0.3,0.6||--ofx14 -i A=solid:0.4,0.4,0.4,0.5 -i Source=solid:0.3,0.3,0.3,0.6 -i Mask=none OutputChannelsR=0 OutputChannelsG=0 OutputChannelsB=0 OutputChannelsA=0 --frames 0"
    "Merge plus, no mask, Mix 0.5|net.sf.openfx.MergePlugin|filter|float|mean=1.05,1.05,1.05,0.85||-i A=solid:0.9,0.9,0.9,0.5 -i Source=solid:0.6,0.6,0.6,0.6 -i Mask=none operation=plus mix=0.5 --frames 0"
    "Merge plus, no mask, Mix 0.5, byte|net.sf.openfx.MergePlugin|filter|byte|mean=1,1,1,0.85||-i A=solid:0.9,0.9,0.9,0.5 -i Source=solid:0.6,0.6,0.6,0.6 -i Mask=none operation=plus mix=0.5 --frames 0"

    # A merge beyond the float range is +inf, not FLT_MAX (openfx-supportext#395): Merge Plus (versions 3 and 2),
    # Roto's over, FrameBlend's Sum
    "Merge plus overflow|net.sf.openfx.MergePlugin|filter|float|max=inf,0,0,1||-i A=solid:3e38,0,0,0.5 -i Source=solid:3e38,0,0,0.5 -i Mask=none operation=plus --frames 0 --window 0,0,1,1"
    "Merge 2 plus overflow|net.sf.openfx.MergePlugin|filter|float|max=inf,0,0,1||-m 2 -i A=solid:3e38,0,0,0.5 -i Source=solid:3e38,0,0,0.5 -i Mask=none operation=plus --frames 0 --window 0,0,1,1"
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version: a mask of 1.5 applies the effect
    # fully, a mask of -0.5 leaves the source; the obsolete version extrapolates (source + 1.5 (effect - source))
    "Merge over mask 1.5|net.sf.openfx.MergePlugin|filter|float|mean=0.5,0,0.5,1||-i A=solid:0.5,0,0,0.5 -i Source=solid:0,0,1,1 -i Mask=solid:1.5,1.5,1.5,1.5"
    "Merge over mask -0.5|net.sf.openfx.MergePlugin|filter|float|mean=0,0,1,1||-i A=solid:0.5,0,0,0.5 -i Source=solid:0,0,1,1 -i Mask=solid:-0.5,-0.5,-0.5,-0.5"
    "Merge 2 over mask 1.5|net.sf.openfx.MergePlugin|filter|float|mean=0.75,0,0.25,1||-m 2 -i A=solid:0.5,0,0,0.5 -i Source=solid:0,0,1,1 -i Mask=solid:1.5,1.5,1.5,1.5"
)
# Merge operators (0 to 38, in the order of the Operation choice), for .github/tools/crc-compare.sh, which checks
# that two builds render the same (#522: the operator is chosen at run time). A and B have colours from -1 to 3
# and alphas from -0.5 to 1.5 (clamped on byte and short), A at (16,8) over B at (0,0), so that some pixels have
# only A, only B or neither, masked (from 0 to 1) at Mix 0.7. The checks are only nonconst. By default: over and
# multiply in Merge 3 at all depths, one operator of each other group in float, over in Merge 2, and over with
# Alpha masking, some channel checkboxes off and Invert Mask, with Alpha inputs, with RGB inputs, and with A
# disconnected (B alone, Merge 3 and Merge 1). RENDERTEST_MERGE_ALL=1 renders every operator in each of these
# (all depths in Merge 3 and Merge 2, float for the others except multiply and over).
_merge_a=file:mergea.pfm+mergea.alpha.pfm@16,8
_merge_b=file:mergeb.pfm+mergeb.alpha.pfm
_merge_m=file:mergea.pfm+mergem.alpha.pfm
for _op in $(seq 0 38); do
    _in="-i Mask=$_merge_m mix=0.7 operation=$_op --frames 0"
    # the depths of the Merge 3 and Merge 2 cases ($_d3, $_d2) and of the other cases ($_dv), none if empty
    _d3= _d2= _dv=
    if [ "${RENDERTEST_MERGE_ALL:-0}" = 1 ]; then
        _d3='*' _d2='*' _dv=float
        case $_op in 26|28) _dv='*' ;; esac
    else
        case $_op in
            28) _d3='*' _d2='*' _dv=float ;;
            26) _d3='*' ;;
            4|9|13|17|35|38) _d3=float ;; # color-dodge, divide, geometric, hue, soft-light, xor
        esac
    fi
    [ -z "$_d3" ] || tests+=("Merge operator $_op|net.sf.openfx.MergePlugin|filter|$_d3|nonconst||-i A=$_merge_a -i Source=$_merge_b $_in")
    [ -z "$_d2" ] || tests+=("Merge 2 operator $_op|net.sf.openfx.MergePlugin|filter|$_d2|nonconst||-m 2 -i A=$_merge_a -i Source=$_merge_b $_in")
    if [ -n "$_dv" ]; then
        tests+=("Merge operator $_op alpha masking, channels|net.sf.openfx.MergePlugin|filter|$_dv|nonconst||-i A=$_merge_a -i Source=$_merge_b $_in screenAlpha=1 AChannelsG=0 BChannelsB=0 OutputChannelsR=0 maskInvert=1")
        tests+=("Merge operator $_op Alpha|net.sf.openfx.MergePlugin|filter|$_dv|nonconst||-i A=$_merge_a#alpha -i Source=$_merge_b#alpha $_in")
        tests+=("Merge operator $_op RGB|net.sf.openfx.MergePlugin|filter|$_dv|nonconst||--components rgba,rgb,alpha -i A=$_merge_a#rgb -i Source=$_merge_b#rgb $_in")
        tests+=("Merge operator $_op B alone|net.sf.openfx.MergePlugin|filter|$_dv|nonconst||-i A=none -i Source=$_merge_b $_in")
    fi
done
# Rows of more than one block of SupportExt's row merge (64 pixels), with huge values (mergewa.pfm, ...; hostDemo
# takes only finite inputs, but +-3e38 overflows to infinities in sums): A at (16,8) over B, masked at Mix 0.7 (and
# without a mask, at Mix 1), so that the rows have runs of A and B, of B alone and of neither. These cases are for .github/tools/crc-compare.sh, which compares their outputs between
# two builds: their check is only the components (the means of results that are infinite, of both signs, or NaN,
# are NaN), and --allow-unwritten compares a NaN result rather than failing the render. By default: over and plus
# in Merge 3 and over in Merge 2, float. RENDERTEST_MERGE_ALL=1: every operator, in Merge 3 at all depths (also
# without a mask) and with Alpha masking, and in Merge 2, float.
_merge_a=file:mergewa.pfm+mergewa.alpha.pfm@16,8
_merge_b=file:mergewb.pfm+mergewb.alpha.pfm
for _op in $(seq 0 38); do
    _in="-i A=$_merge_a -i Source=$_merge_b -i Mask=file:mergewm.alpha.pfm mix=0.7 operation=$_op --frames 0 --allow-unwritten"
    _d3= _d2= _dm= _dn=
    if [ "${RENDERTEST_MERGE_ALL:-0}" = 1 ]; then
        _d3='*' _d2=float _dm=float _dn='*'
    else
        case $_op in
            28) _d3=float _d2=float _dn=float ;; # over
            31) _d3=float ;; # plus
        esac
    fi
    [ -z "$_d3" ] || tests+=("Merge operator $_op wide, huge values|net.sf.openfx.MergePlugin|filter|$_d3|comps=RGBA||$_in")
    [ -z "$_d2" ] || tests+=("Merge 2 operator $_op wide, huge values|net.sf.openfx.MergePlugin|filter|$_d2|comps=RGBA||-m 2 $_in")
    [ -z "$_dm" ] || tests+=("Merge operator $_op wide, huge values, alpha masking|net.sf.openfx.MergePlugin|filter|$_dm|comps=RGBA||$_in screenAlpha=1")
    [ -z "$_dn" ] || tests+=("Merge operator $_op wide, huge values, no mask|net.sf.openfx.MergePlugin|filter|$_dn|comps=RGBA||-i A=$_merge_a -i Source=$_merge_b -i Mask=none operation=$_op --frames 0 --allow-unwritten")
done
# Merge 1 with A disconnected takes B alone whatever the operator
tests+=("Merge 1 operator 28 B alone|net.sf.openfx.MergePlugin|filter|float|nonconst||-m 1 -i A=none -i Source=$_merge_b -i Mask=$_merge_m mix=0.7 operation=28 --frames 0 BChannelsG=0")
unset _merge_a _merge_b _merge_m _op _in _d3 _d2 _dv _dm _dn
