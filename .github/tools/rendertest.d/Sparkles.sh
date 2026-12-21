# shellcheck shell=bash
# The renders of Sparkles, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # the default rays added to a grey input (alpha kept), and no ray (thickness 0: the input)
    "Sparkles default rays|net.sf.openfx.Sparkles|filter|float|notidentity+tol=1e-5+mean=0.10678,0.10678,0.10678,0.5||-i Source=solid:0.1,0.1,0.1,0.5 position=360,288 --frames 0"
    "Sparkles fireworks|net.sf.openfx.Sparkles|filter|float|notidentity+tol=1e-5+mean=0.10300,0.10300,0.10300,0.5||-i Source=solid:0.1,0.1,0.1,0.5 position=360,288 mode=2 --frames 0"
    # the Sparkles mode, each Effect, and the visibility mask (the input's alpha of 0.5 halves the rays);
    # the tolerance catches the loss of a few rays
    "Sparkles sparkles mode|net.sf.openfx.Sparkles|filter|float|notidentity+tol=1e-5+mean=0.10078,0.10078,0.10078,0.5||-i Source=solid:0.1,0.1,0.1,0.5 position=360,288 mode=1 --frames 0"
    "Sparkles broken rays|net.sf.openfx.Sparkles|filter|float|notidentity+tol=1e-5+mean=0.10502,0.10502,0.10502,0.5||-i Source=solid:0.1,0.1,0.1,0.5 position=360,288 brokenRays=1 brokenAffected=100 brokenHoles=1 brokenStart=0.2 --frames 0"
    # (Sparkle Crawl acts in the Sparkles and Fireworks modes only; at a Motion of 0, the rays are uncrawled: the mean of
    # "Sparkles fireworks"; Ray Fade does nothing in the Fireworks mode: the same mean at 0 and at the default 30)
    "Sparkles crawl|net.sf.openfx.Sparkles|filter|float|notidentity+tol=1e-5+mean=0.10031,0.10031,0.10031,0.5||-i Source=solid:0.1,0.1,0.1,0.5 position=360,288 mode=1 sparkleCrawl=1 motion=100 --frames 0"
    "Sparkles fireworks crawl motion 20 direction 90|net.sf.openfx.Sparkles|filter|float|notidentity+tol=1e-5+mean=0.10183,0.10183,0.10183,0.5||-i Source=solid:0.1,0.1,0.1,0.5 position=360,288 mode=2 sparkleCrawl=1 motion=20 direction=90 --frames 0"
    "Sparkles fireworks crawl motion 20 direction 90 ray fade 0|net.sf.openfx.Sparkles|filter|float|notidentity+tol=1e-5+mean=0.10183,0.10183,0.10183,0.5||-i Source=solid:0.1,0.1,0.1,0.5 position=360,288 mode=2 sparkleCrawl=1 motion=20 direction=90 fadeTolerance=0 --frames 0"
    "Sparkles fireworks crawl motion 0|net.sf.openfx.Sparkles|filter|float|notidentity+tol=1e-5+mean=0.10300,0.10300,0.10300,0.5||-i Source=solid:0.1,0.1,0.1,0.5 position=360,288 mode=2 sparkleCrawl=1 motion=0 --frames 0"
    # rays shorter than the edge of their end (Size 1.2): Sparkle Crawl at a Motion of 0 draws them uncrawled, the
    # same as without it (the same mean and maximum); each is a dot at the light (the maximum was 0.237069 when they
    # were drawn as segments). The maximum catches a build that drops them (it renders the input, a maximum of 0.1);
    # the mean, 1e-7 above the input's, does not
    "Sparkles fireworks short rays|net.sf.openfx.Sparkles|filter|float|notidentity+tol=1e-6+mean=0.1000001,0.1000001,0.1000001,0.5+max=0.1116492,0.1116492,0.1116492,0.5||-i Source=solid:0.1,0.1,0.1,0.5 position=360,288 mode=2 size=1.2 --frames 0"
    "Sparkles fireworks short rays crawl motion 0|net.sf.openfx.Sparkles|filter|float|notidentity+tol=1e-6+mean=0.1000001,0.1000001,0.1000001,0.5+max=0.1116492,0.1116492,0.1116492,0.5||-i Source=solid:0.1,0.1,0.1,0.5 position=360,288 mode=2 size=1.2 sparkleCrawl=1 motion=0 --frames 0"
    # rays of 1.79 pixels, dots, with Broken Rays: their breaks follow the position on the ray, as at 1.81 pixels (a
    # build that breaks the dot as a whole renders the input, a maximum of 0.1)
    "Sparkles fireworks short ray broken|net.sf.openfx.Sparkles|filter|float|notidentity+tol=1e-5+max=1.031213,1.031213,1.031213,0.5||-i Source=solid:0.1,0.1,0.1,0.5 position=360,288 mode=2 rayFalloff=1 sparkFalloff=0.3 size=1.79 brokenRays=1 brokenAffected=100 brokenHoles=1 brokenStart=0.3 --frames 0"
    "Sparkles sparks|net.sf.openfx.Sparkles|filter|float|notidentity+tol=1e-5+mean=0.10174,0.10174,0.10174,0.5||-i Source=solid:0.1,0.1,0.1,0.5 position=360,288 sparks=1 sparksDirection=90 sparksAngle=60 --frames 0"
    "Sparkles mask|net.sf.openfx.Sparkles|filter|float|notidentity+tol=1e-5+mean=0.10339,0.10339,0.10339,0.5||-i Source=solid:0.1,0.1,0.1,0.5 position=360,288 vismask=4 --frames 0"
    # the weights of the visibility mask, 1 - (3 t^2 - 2 t^3) along x and y (t: the distance relative to Mask Blur), on a
    # checker alpha: the rays are scaled by the mask's mean, 0.70991 (the rays' mass at a mask of 1 is 0.0067778 of the
    # mean); the (1 - t^2)^2 weights would give 0.69468, a mean of 0.504708
    "Sparkles mask checker|net.sf.openfx.Sparkles|filter|float|notidentity+tol=1e-5+mean=0.504812,0.504812,0.504812,0.5||-i Source=checker:16 position=371,301 vismask=4 vismaskSize=10 --frames 0"
    # a very negative Ray Falloff with Anamorphic: the power overflows, the clip to 1 keeps every pixel finite, and
    # the rays keep their width (their cross-section ends at its reach)
    "Sparkles falloff -1000, anamorphic|net.sf.openfx.Sparkles|filter|float|notidentity+tol=1e-5+mean=0.17813,0.17813,0.17813,0.5||-i Source=solid:0.1,0.1,0.1,0.5 position=360,288 rayFalloff=-1000 anamorphic=1.5 --frames 0"
    "Sparkles falloff -1000, anamorphic, thickness 1|net.sf.openfx.Sparkles|filter|float|notidentity+tol=1e-5+mean=0.18906,0.18906,0.18906,0.5||-i Source=solid:0.1,0.1,0.1,0.5 position=360,288 rayFalloff=-1000 anamorphic=1.5 rayThick=1 --frames 0"
    # the visibility mask at a low render scale (Mask Blur 1 is an eighth of a pixel there: the nearest pixel); the
    # rays keep their mass at any scale: the mean of "Sparkles mask", within 2 % of the rays' part
    "Sparkles mask scale 1/8|net.sf.openfx.Sparkles|filter|float|notidentity+tol=7e-5+mean=0.10339,0.10339,0.10339,0.5||-i Source=solid:0.1,0.1,0.1,0.5 position=360,288 vismask=4 vismaskSize=1 --scale 0.125 --frames 0"
    "Sparkles no ray|net.sf.openfx.Sparkles|filter|float|tol=1e-6+mean=0.1,0.1,0.1,0.5||-i Source=solid:0.1,0.1,0.1,0.5 position=360,288 rayThick=0 --frames 0"
)
