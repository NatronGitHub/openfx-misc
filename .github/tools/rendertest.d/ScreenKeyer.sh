# shellcheck shell=bash
# The renders of ScreenKeyer, sourced by rendertest.sh (see the format of its test
# list there).
#
# Screen colour S = (0.2, 0.3, 0.9) (blue primary, balance 0.5): the screen saturation is
# 0.9 - 0.5 * 0.2 - 0.5 * 0.3 = 0.65. The source X = (0.35, 0.3, 0.4) has the saturation 0.075,
# so the key is k = 0.075 / 0.65 = 0.115385, the despilled colour D = X - k S = (0.326923,
# 0.265385, 0.296154) and the matte max(1 - k, max D) = 0.884615.
# balanceSet=1 comes first: each user edit of the Screen Colour otherwise sets the balance (0.95
# for this blue screen), see the balance tests below.
_sk="-i Source=solid:0.35,0.3,0.4,1 -i InM=none -i OutM=none -i Bg=none balanceSet=1 screenColor=0.2,0.3,0.9"
tests+=(
    # the pure screen colour is fully keyed
    "ScreenKeyer screen colour|net.sf.openfx.ScreenKeyer|general|float|mean=0,0,0,0||-i Source=solid:0.2,0.3,0.9,1 -i InM=none -i OutM=none -i Bg=none balanceSet=1 screenColor=0.2,0.3,0.9"
    # a grey (here the default black) screen colour keys nothing: the source, opaque
    "ScreenKeyer black screen|net.sf.openfx.ScreenKeyer|general|float|mean=0.35,0.3,0.4,1||-i Source=solid:0.35,0.3,0.4,0.5 -i InM=none -i OutM=none -i Bg=none"
    "ScreenKeyer key and despill|net.sf.openfx.ScreenKeyer|general|float byte short|mean=0.3269,0.2654,0.2962,0.8846+tol=0.005||$_sk"
    # Clip White 0.6 raises the matte to 1; Hard Colour adds (1 - 0.884615) times red
    "ScreenKeyer clip white hard colour|net.sf.openfx.ScreenKeyer|general|float|mean=0.4423,0.2654,0.2962,1+tol=0.0005||$_sk screenClipMax=0.6 screenReplace=2 screenReplaceColor=1,0,0"
    # the outside mask 0.4 multiplies colour and matte by 0.6
    "ScreenKeyer outside mask|net.sf.openfx.ScreenKeyer|general|float|mean=0.1962,0.1592,0.1777,0.5308+tol=0.0005||${_sk/-i OutM=none/-i OutM=solid:0,0,0,0.4} outsideComponent=3"
    # the inside mask 0.4 blends towards the opaque pixel D + (1 - 0.884615) green
    "ScreenKeyer inside mask hard colour|net.sf.openfx.ScreenKeyer|general|float|mean=0.3269,0.3115,0.2962,0.9308+tol=0.0005||${_sk/-i InM=none/-i InM=solid:0,0,0,0.4} insideComponent=3 insideReplace=2 insideReplaceColor=0,1,0"
    # the spatial stages leave a uniform matte unchanged
    "ScreenKeyer softness dilate despot|net.sf.openfx.ScreenKeyer|general|float|mean=0.3269,0.2654,0.2962,0.8846+tol=0.0005||$_sk screenSoftness=3 screenDilate=1.5 screenDespotBlack=2 screenDespotWhite=1"
    # The sizes are pixels whatever the pixel aspect ratio (hostDemo's is 16/15): a Screen Dilate
    # of 0.4 gives the first screen pixel past the edge of the binary matte the weight 0.4 of its
    # neighbour, along x and along y (0.434 if the size were multiplied by the aspect).
    "ScreenKeyer dilate along x at PAR 16/15|net.sf.openfx.ScreenKeyer|filter|float|mean=0.4,0.4,0.4,1+tol=1e-6||-i Source=file:skhstep.pfm balanceSet=1 screenColor=0.2,0.3,0.9 screenDilate=0.4 screenReplace=0 show=2 --frames 0 --window 32,24,33,25"
    "ScreenKeyer dilate along y at PAR 16/15|net.sf.openfx.ScreenKeyer|filter|float|mean=0.4,0.4,0.4,1+tol=1e-6||-i Source=file:skvstep.pfm balanceSet=1 screenColor=0.2,0.3,0.9 screenDilate=0.4 screenReplace=0 show=2 --frames 0 --window 32,24,33,25"
    # The grow skips an offset whose heavier left or lower kernel neighbour is at least as large:
    # just past a straight edge, a Screen Dilate of 0.75 visits (-1,-1) (weight 0.33579), then
    # (-1,0) (weight 0.75): 0.33579 + 0.75 * 0.66421 = 0.83395, and skips (-1,1) (0.88971 without
    # the skip; the sub-pixel coverage is 0.75).
    "ScreenKeyer grow skip|net.sf.openfx.ScreenKeyer|filter|float|mean=0.83395,0.83395,0.83395,1+tol=2e-5||-i Source=file:skhstep.pfm balanceSet=1 screenColor=0.2,0.3,0.9 screenDilate=0.75 screenReplace=0 show=2 --frames 0 --window 32,24,33,25"
    # The pixels that a Colour crop fills keep the Edge Colour's own key, clipped, whatever the
    # spatial sizes: with Left 0.5 and a Screen Softness of 2, the filled pixel x = 2 has the screen
    # matte of the Edge Colour, 0 for the Screen Colour itself, 1 for a green or a black one, as with
    # every size at 0.
    "ScreenKeyer Colour crop, screen colour, softness|net.sf.openfx.ScreenKeyer|general|float|mean=0,0,0,1+tol=1e-6||$_sk cropLeft=0.5 cropEdgeColor=0.2,0.3,0.9,1 screenSoftness=2 show=2 --frames 0 --window 2,10,3,11"
    "ScreenKeyer Colour crop, screen colour, no softness|net.sf.openfx.ScreenKeyer|general|float|mean=0,0,0,1+tol=1e-6||$_sk cropLeft=0.5 cropEdgeColor=0.2,0.3,0.9,1 show=2 --frames 0 --window 2,10,3,11"
    "ScreenKeyer Colour crop, green, softness|net.sf.openfx.ScreenKeyer|general|float|mean=1,1,1,1+tol=1e-6||$_sk cropLeft=0.5 cropEdgeColor=0.1,0.9,0.2,1 screenSoftness=2 show=2 --frames 0 --window 2,10,3,11"
    "ScreenKeyer Colour crop, black, softness|net.sf.openfx.ScreenKeyer|general|float|mean=1,1,1,1+tol=1e-6||$_sk cropLeft=0.5 cropEdgeColor=0,0,0,0 screenSoftness=2 show=2 --frames 0 --window 2,10,3,11"
    # The Inside Mask view with Add To Inside Mask shows the mask that the matte uses, as grey with an
    # alpha of 1: m + a (1 - m) = 0.75 for an inside mask and a source alpha of 0.5, and the Edge
    # Colour's alpha 0.5 (not its colour) where a Colour crop fills the source.
    "ScreenKeyer view Inside Mask, Add To Inside Mask|net.sf.openfx.ScreenKeyer|general|float|mean=0.75,0.75,0.75,1+tol=1e-6||-i Source=solid:0.2,0.3,0.9,0.5 -i InM=solid:0,0,0,0.5 -i OutM=none -i Bg=none balanceSet=1 screenColor=0.2,0.3,0.9 insideComponent=3 sourceAlphaHandling=1 show=3 --frames 0"
    "ScreenKeyer view Inside Mask, Add To Inside Mask, Colour crop|net.sf.openfx.ScreenKeyer|general|float|mean=0.5,0.5,0.5,1+tol=1e-6||$_sk sourceAlphaHandling=1 cropLeft=0.5 cropEdgeColor=0.3,0.6,0.9,0.5 show=3 --frames 0 --window 2,10,3,11"
    # Outside its region of definition a mask input is transparent black, so an inverted component
    # is 1 there: an InM of one pixel with Inverted Luminance makes the Combined Matte 1 elsewhere
    # (0.884615, the key's matte, if the mask were 0 there).
    "ScreenKeyer inverted mask outside its region of definition|net.sf.openfx.ScreenKeyer|general|float|mean=1,1,1,1+tol=1e-6||${_sk/-i InM=none/-i InM=rod:0,0,1,1} insideComponent=2 show=5 --frames 0 --window 10,10,11,11"
    # The inside mask adds to the processed matte, not to the Screen Matte view's max(matte, colour):
    # Clip Black 0.9 takes the matte 0.884615 to 0, the despilled colour's largest channel is 0.326923
    # (Replace None keeps it), and an inside mask of 0.4 (Inside Replace None) gives the Combined
    # Matte max(0 + 0.4 (1 - 0), 0.326923) = 0.4 (0.596154 if it added to 0.326923).
    "ScreenKeyer inside mask on the processed matte|net.sf.openfx.ScreenKeyer|general|float|mean=0.4,0.4,0.4,1+tol=1e-6||${_sk/-i InM=none/-i InM=solid:0,0,0,0.4} insideComponent=3 insideReplace=0 screenClipMin=0.9 screenReplace=0 show=5 --frames 0"
    # Source Alpha Normal clamps the source alpha to [0, 1]: a source alpha of 1.5 leaves the key and
    # despill result (D, 0.884615) unchanged (times 1.5 if it were not capped), and one of -0.5 gives
    # transparent black (the colour and the alpha times -0.5 if it were not clamped)
    "ScreenKeyer source alpha Normal above 1|net.sf.openfx.ScreenKeyer|general|float|mean=0.3269,0.2654,0.2962,0.8846+tol=0.0005||${_sk/solid:0.35,0.3,0.4,1/solid:0.35,0.3,0.4,1.5} sourceAlphaHandling=2 --frames 0"
    "ScreenKeyer source alpha Normal below 0|net.sf.openfx.ScreenKeyer|general|float|mean=0,0,0,0+tol=1e-6||${_sk/solid:0.35,0.3,0.4,1/solid:0.35,0.3,0.4,-0.5} sourceAlphaHandling=2 --frames 0"
    # Add To Inside Mask clamps the source alpha to [0, 1] too: a source alpha of 1.5 without an InM
    # gives an inside mask of 1 (1.5 if it were not clamped), which the Inside Mask view shows
    "ScreenKeyer Add To Inside Mask above 1|net.sf.openfx.ScreenKeyer|general|float|mean=1,1,1,1+tol=1e-6||${_sk/solid:0.35,0.3,0.4,1/solid:0.35,0.3,0.4,1.5} sourceAlphaHandling=1 show=3 --frames 0"
    # and a source alpha of -0.5 adds nothing to an InM of 0.4, which the view shows as it is
    # (0.4 - 0.5 (1 - 0.4) = 0.1 if the source alpha were not clamped)
    "ScreenKeyer Add To Inside Mask below 0, with InM|net.sf.openfx.ScreenKeyer|general|float|mean=0.4,0.4,0.4,1+tol=1e-6||-i Source=solid:0.35,0.3,0.4,-0.5 -i InM=solid:0,0,0,0.4 -i OutM=none -i Bg=none balanceSet=1 screenColor=0.2,0.3,0.9 insideComponent=3 sourceAlphaHandling=1 show=3 --frames 0"
    # and the matte 0.884615 + 1 (1 - 0.884615) = 1 in the Combined Matte (1.057692 if it were not)
    "ScreenKeyer final alpha with a source alpha above 1|net.sf.openfx.ScreenKeyer|general|float|mean=1,1,1,1+tol=1e-6||${_sk/solid:0.35,0.3,0.4,1/solid:0.35,0.3,0.4,1.5} sourceAlphaHandling=1 insideReplace=0 show=5 --frames 0"
    # A screen colour that is not grey but has no saturation at its balance ((0.1, 0.7, 0.7) at a
    # balance of 1) keys nothing, as a grey one: each pixel passes unchanged with an alpha of 1,
    # whatever the sign of its saturation.
    "ScreenKeyer zero-saturation screen, negative saturation|net.sf.openfx.ScreenKeyer|general|float|mean=0.2,0.1,0.5,1+tol=1e-6||-i Source=solid:0.2,0.1,0.5,1 -i InM=none -i OutM=none -i Bg=none balanceSet=1 screenColor=0.1,0.7,0.7 screenBalance=1 --frames 0"
    "ScreenKeyer zero-saturation screen, positive saturation|net.sf.openfx.ScreenKeyer|general|float|mean=0.2,0.5,0.1,1+tol=1e-6||-i Source=solid:0.2,0.5,0.1,1 -i InM=none -i OutM=none -i Bg=none balanceSet=1 screenColor=0.1,0.7,0.7 screenBalance=1 --frames 0"
    # The tuning curve is the warp of its five levels evaluated exactly: at white, with Midtones Gain 2
    # and Shadow and Highlights Gains 0, G(1) = 2/12, so (0.1, 0.15, 1), of saturation 0.875, keys by
    # k = (2 (0.875) + (2/12 - 1) 2) / 1.3 = 0.064103: D = (0.087179, 0.130769, 0.942308), alpha
    # 0.942308 (a 1024-entry table read at 1023 v, the compatibility build's, gives 0.939593 in blue).
    "ScreenKeyer tuning at white|net.sf.openfx.ScreenKeyer|general|float|mean=0.087179,0.130769,0.942308,0.942308+tol=2e-6||-i Source=solid:0.1,0.15,1,1 -i InM=none -i OutM=none -i Bg=none balanceSet=1 screenColor=0.2,0.3,0.9 shadowGain=0 midtonesGain=2 highlightsGain=0 --frames 0"
    "ScreenKeyer view status|net.sf.openfx.ScreenKeyer|general|float|mean=0.5,0.5,0.5,1+tol=0.0005||$_sk show=6"
    # a huge key (gain 1e10 on a blue of 3e38: about 1e58) removes the whole pixel: the despilled
    # colour and the matte are 0, never NaN, also through the spatial stages
    "ScreenKeyer huge key|net.sf.openfx.ScreenKeyer|general|float|mean=0,0,0,0||-i Source=solid:0,0,3e38,1 -i InM=none -i OutM=none -i Bg=none balanceSet=1 screenColor=0.2,0.3,0.9 screenGain=1e10 screenSoftness=2 screenDilate=1"
    "ScreenKeyer filter context|net.sf.openfx.ScreenKeyer|filter|float|mean=0.3269,0.2654,0.2962,0.8846+tol=0.0005||-i Source=solid:0.35,0.3,0.4,1 balanceSet=1 screenColor=0.2,0.3,0.9"
    # Each user edit of the Screen Colour sets the Screen Balance: 0.95 when blue is larger than red
    # and green, else 0.5 (ties included); a balance set by hand turns balanceSet on, which stops it.
    "ScreenKeyer balance from a blue screen|net.sf.openfx.ScreenKeyer|general|float|value:screenBalance=0.95+value:balanceSet=0||-i Source=solid:0.35,0.3,0.4,1 -i InM=none -i OutM=none -i Bg=none screenColor=0.2,0.3,0.9 --frames 0"
    "ScreenKeyer balance from a green screen|net.sf.openfx.ScreenKeyer|general|float|value:screenBalance=0.5+value:balanceSet=0||-i Source=solid:0.35,0.3,0.4,1 -i InM=none -i OutM=none -i Bg=none screenColor=0.2,0.3,0.9 screenColor=0.1,0.8,0.2 --frames 0"
    "ScreenKeyer balance from a tie|net.sf.openfx.ScreenKeyer|general|float|value:screenBalance=0.5+value:balanceSet=0||-i Source=solid:0.35,0.3,0.4,1 -i InM=none -i OutM=none -i Bg=none screenColor=0.2,0.3,0.9 screenColor=0.5,0.2,0.5 --frames 0"
    "ScreenKeyer balance set by hand|net.sf.openfx.ScreenKeyer|general|float|value:screenBalance=0.7+value:balanceSet=1||-i Source=solid:0.35,0.3,0.4,1 -i InM=none -i OutM=none -i Bg=none screenBalance=0.7 screenColor=0.2,0.3,0.9 --frames 0"
)
unset _sk
