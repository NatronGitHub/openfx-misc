# shellcheck shell=bash
# The renders of ImageStatistics, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # ImageStatistics: the analysis buttons (pressed with -s, instanceChanged with
    # kOfxChangeUserEdited) set keys at the analyzed frames; the output is the input.
    # hostDemo's input frame range is 0..25. HSVL: hue in degrees, L=(min+max)/2. The ramp is (x+0.5)/720.
    "ImageStatistics frame|net.sf.openfx.ImageStatistics|filter|float|mean=0.25,0.5,0.75,1+value:statMean=0.25,0.5,0.75,1+keys:statMean=1+keys:statHSVLMean=0+value:autoCropMode=0||-i Source=solid:0.25,0.5,0.75,1 -s analyzeFrame"
    "ImageStatistics frame t=1|net.sf.openfx.ImageStatistics|filter|float|value:statMax=0.999306,0.999306,0.999306,0.999306+keys:statMax=1+keyrange:statMax=1,1||-i Source=ramp -s analyzeFrame@1"
    "ImageStatistics HSVL|net.sf.openfx.ImageStatistics|filter|float|value:statHSVLMean=210,0.666667,0.75,0.5+keys:statHSVLMean=1+keys:statMean=0||-i Source=solid:0.25,0.5,0.75,1 -s analyzeFrameHSVL"
    "ImageStatistics sequence|net.sf.openfx.ImageStatistics|filter|float|keys:statMean=26+keyrange:statMean=0,25||--frames 0,1,2 -i Source=ramp -s analyzeSequence"

    # Custom with Frame Range 1-1 (its default) starts from the input range
    "ImageStatistics custom|net.sf.openfx.ImageStatistics|filter|float|value:frameRange=0,25||-i Source=ramp sequenceRange=Custom"
    # Input Range sets Frame Range to the whole frames of the input's range; a range without a whole frame
    # leaves it unchanged (1-1, its default), as does selecting Custom then
    "ImageStatistics input range|net.sf.openfx.ImageStatistics|filter|float|value:frameRange=3,7||-i Source=ramp~2.5,7.5 -s inputRange"
    "ImageStatistics input range, no whole frame|net.sf.openfx.ImageStatistics|filter|float|value:frameRange=1,1||-i Source=ramp~10.25,10.75 -s inputRange"
    "ImageStatistics custom, no whole frame|net.sf.openfx.ImageStatistics|filter|float|value:frameRange=1,1||-i Source=ramp~10.25,10.75 sequenceRange=Custom"
    "ImageStatistics custom 5-7|net.sf.openfx.ImageStatistics|filter|float|keys:statMean=3+keyrange:statMean=5,7||-i Source=ramp frameRange=5,7 sequenceRange=Custom -s analyzeSequence"

    # the box of the non-black pixels, in canonical coordinates: the file pixels
    # (110,58)-(142,74) at the project PAR 768/720 (x * 16/15). RGBA: the
    # pixels are opaque, so the box is the whole input (100,50)-(164,98).
    "ImageStatistics auto crop|net.sf.openfx.ImageStatistics|filter|float|value:autoCropBottomLeft=117.333333,58+value:autoCropSize=34.133333,16+keys:autoCropSize=1||-i Source=file:autocrop.pfm@100,50 -s analyzeFrameAutoCrop"
    "ImageStatistics auto crop RGBA|net.sf.openfx.ImageStatistics|filter|float|value:autoCropBottomLeft=106.666667,50+value:autoCropSize=68.266667,48||-i Source=file:autocrop.pfm@100,50 autoCropMode=RGBA -s analyzeFrameAutoCrop"

    # Degenerate inputs that used to give NaN or infinite values (NaN audit): the outputs must be
    # finite (a NaN output pixel fails hostDemo). A 2-pixel analysis (size 1x1 at PAR 768/720) has
    # no skewness and kurtosis: 0 (it was infinity).
    "ImageStatistics 2 pixels|net.sf.openfx.ImageStatistics|filter|float|value:statSkewness=0,0,0,0+value:statKurtosis=0,0,0,0||-i Source=ramp restrictToRectangle=1 bottomLeft=100,100 size=1,1 -s analyzeFrame"

    # Any render scale (issue #66: OFX 1.1 hosts such as VEGAS cannot be refused one; getRoD and
    # isIdentity used to fail): below full resolution the effect is an identity and analyzes
    # nothing. hostDemo presses the button at render scale 1, so the key is set.
    "ImageStatistics scale 0.5|net.sf.openfx.ImageStatistics|filter|*|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 --scale 0.5"
    "ImageStatistics frame scale 0.5|net.sf.openfx.ImageStatistics|filter|float|identity+mean=0.25,0.5,0.75,1+value:statMean=0.25,0.5,0.75,1+keys:statMean=1||-i Source=solid:0.25,0.5,0.75,1 -s analyzeFrame --scale 0.5"
    "ImageStatistics auto crop seq|net.sf.openfx.ImageStatistics|filter|float|value:autoCropSize=34.133333,16+keys:autoCropBottomLeft=26+keys:autoCropSize=26+keyrange:autoCropSize=0,25||-i Source=file:autocrop.pfm@100,50 -s analyzeSequenceAutoCrop"
)
