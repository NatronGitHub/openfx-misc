# shellcheck shell=bash
# The renders of Copy, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Copy: by default B with the alpha of A; A disconnected: B (an identity); B disconnected: black with A's alpha
    "Copy default|net.sf.openfx.CopyPlugin|general|*|notidentity+comps=RGBA+mean=0.5,0.6,0.7,0.4||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none"
    "Copy A none|net.sf.openfx.CopyPlugin|general|*|identity+mean=0.5,0.6,0.7,0.8||-i A=none -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none"
    "Copy B none|net.sf.openfx.CopyPlugin|general|*|comps=RGBA+mean=0,0,0,0.4||-i A=solid:0.1,0.2,0.3,0.4 -i B=none -i Mask=none"

    # each pair reads A (no chaining), None writes 0, the later pair into a channel wins
    "Copy pairs|net.sf.openfx.CopyPlugin|general|*|mean=0.3,0.1,0,0.8||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none from0=G to0=R from1=None to1=B from2=B to2=R from3=R to3=G"
    "Copy Layer Copy RGBA|net.sf.openfx.CopyPlugin|general|*|mean=0.1,0.2,0.3,0.4||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none to0=None layerCopy=RGBA"
    "Copy Layer Copy RGB, A alpha only|net.sf.openfx.CopyPlugin|general|*|identity+mean=0.5,0.6,0.7,0.8||-i A=solid:0.1,0.2,0.3,0.4#alpha -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none to0=None layerCopy=RGB"

    # the components: those of B and the channels written
    "Copy RGB B|net.sf.openfx.CopyPlugin|general|*|comps=RGBA+premult=UnPreMultiplied+mean=0.5,0.6,0.7,0.4||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,1#rgb -i Mask=none"

    # an RGB output on a host that supports it (hostDemo --components: the default is RGBA and Alpha,
    # where the output is RGBA)
    "Copy RGB B, Layer Copy RGB|net.sf.openfx.CopyPlugin|general|*|comps=RGB+premult=Opaque+mean=0.1,0.2,0.3||--components rgba,rgb,alpha -i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,1#rgb -i Mask=none to0=None layerCopy=RGB"
    "Copy RGB B, Layer Copy RGB, RGBA host|net.sf.openfx.CopyPlugin|general|*|comps=RGBA+mean=0.1,0.2,0.3,0||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,1#rgb -i Mask=none to0=None layerCopy=RGB"

    # mask and mix: the copy mixed with B by mask times mix
    "Copy mask|net.sf.openfx.CopyPlugin|general|*|notidentity+mean=0.3,0.4,0.5,0.6||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=solid:0.5,0.5,0.5,0.5 to0=None layerCopy=RGBA"
    "Copy mix|net.sf.openfx.CopyPlugin|general|*|notidentity+mean=0.3,0.4,0.5,0.6||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none to0=None layerCopy=RGBA mix=0.5"
    # a Mix above 1 (from a host that does not enforce the hard range) is clamped to 1 before the mask weighs it
    "Copy mask 0.25, mix 2|net.sf.openfx.CopyPlugin|general|*|notidentity+mean=0.4,0.5,0.6,0.7||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=solid:0.25,0.25,0.25,0.25 to0=None layerCopy=RGBA mix=2"
    "Copy mask and mix|net.sf.openfx.CopyPlugin|general|*|mean=0.4,0.5,0.6,0.7||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=solid:0.5,0.5,0.5,0.5 to0=None layerCopy=RGBA mix=0.5"
    "Copy inverted mask|net.sf.openfx.CopyPlugin|general|*|mean=0.42,0.52,0.62,0.72||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=solid:0.8,0.8,0.8,0.8 to0=None layerCopy=RGBA maskInvert=1"
    # the weight, the mask times Mix, is clamped to [0, 1], not the mask: 0.75 for a mask of 1.5 and Mix 0.5; with
    # Fringe and Invert Mask, 0.5 (1 + 4 x 0.1 x 1.1) = 0.72 for a mask of -0.1
    "Copy mask 1.5, mix 0.5|net.sf.openfx.CopyPlugin|general|float|mean=0.2,0.3,0.4,0.5||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=solid:1.5,1.5,1.5,1.5 to0=None layerCopy=RGBA mix=0.5"
    "Copy fringe inverted mask -0.1, mix 0.5|net.sf.openfx.CopyPlugin|general|float|mean=0.212,0.312,0.412,0.512||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=solid:-0.1,-0.1,-0.1,-0.1 to0=None layerCopy=RGBA maskFringe=1 maskInvert=1 mix=0.5"
    "Copy mask from B 1.5, mix 0.5|net.sf.openfx.CopyPlugin|general|float|mean=0.2,0.3,0.4,0.675||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,1.5 -i Mask=none to0=None layerCopy=RGBA maskChannelInput=A mix=0.5"
    "Copy mix 0|net.sf.openfx.CopyPlugin|general|*|identity+mean=0.5,0.6,0.7,0.8||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none mix=0"

    # a mix of 0 with an RGB B: the output is B, but RGBA (the alpha is written), so not an identity
    "Copy mix 0, RGB B|net.sf.openfx.CopyPlugin|general|*|notidentity+comps=RGBA+mean=0.5,0.6,0.7,0||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,1#rgb -i Mask=none mix=0"

    # A disconnected: copying a channel into itself, or Layer Copy, changes nothing, also with
    # (Un)premult by an alpha of 0; the defaults with an RGB B give B with an alpha of 0
    "Copy A none, red into red, unpremult|net.sf.openfx.CopyPlugin|general|*|identity+mean=0.5,0.6,0.7,0||-i A=none -i B=solid:0.5,0.6,0.7,0 -i Mask=none from0=R to0=R unpremult=A"
    "Copy A none, Layer Copy RGBA, unpremult|net.sf.openfx.CopyPlugin|general|*|identity+mean=0.5,0.6,0.7,0||-i A=none -i B=solid:0.5,0.6,0.7,0 -i Mask=none to0=None layerCopy=RGBA unpremult=A"
    "Copy A none, RGB B|net.sf.openfx.CopyPlugin|general|*|notidentity+comps=RGBA+mean=0.5,0.6,0.7,0||-i A=none -i B=solid:0.5,0.6,0.7,1#rgb -i Mask=none"

    # the mask from B's alpha (0.8), over the Mask input
    "Copy mask from B|net.sf.openfx.CopyPlugin|general|*|mean=0.18,0.28,0.38,0.48||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=solid:0,0,0,0 to0=None layerCopy=RGBA maskChannelInput=A"
    # outside B's RoD (inside A's: Bounding Box Union), B has no image and its alpha, the mask, is 0: the output is B
    # (black), or A with Invert Mask
    "Copy mask from B, outside B|net.sf.openfx.CopyPlugin|general|*|mean=0,0,0,0||-i A=solid:0.1,0.2,0.3,0.4 -i B=rod:0,0,100,100 -i Mask=none to0=None layerCopy=RGBA maskChannelInput=A --window 200,200,210,210"
    "Copy inverted mask from B, outside B|net.sf.openfx.CopyPlugin|general|*|mean=0.1,0.2,0.3,0.4||-i A=solid:0.1,0.2,0.3,0.4 -i B=rod:0,0,100,100 -i Mask=none to0=None layerCopy=RGBA maskChannelInput=A maskInvert=1 --window 200,200,210,210"

    # unpremult by B's alpha (0.8): the copied channels times 0.8 (inverted: 0.2); alpha is not copied
    "Copy unpremult|net.sf.openfx.CopyPlugin|general|*|mean=0.08,0.16,0.24,0.8||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none to0=None layerCopy=RGB unpremult=A"
    "Copy unpremult inverted|net.sf.openfx.CopyPlugin|general|*|mean=0.02,0.04,0.06,0.8||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none to0=None layerCopy=RGB unpremult=A premultInvert=1"
    # the edges of the (un)premult weight, the reference rule (SupportExt #414): 0 where B's alpha is 0 or less (-inf
    # included), the alpha in (0, 1), 1 where it is 1 or more (+inf and NaN included); on pe.pfm, A's colour times
    # the mean weight, 3.75 / 8 for pefin's columns, 1 for NaN and +inf (and 1 on the right half), 1/2 for -inf;
    # inverted, 1 - NaN is NaN, so 1 on the left half, and 0 on the right (in B's 64x48 box: A covers the project)
    "Copy unpremult, alpha edges|net.sf.openfx.CopyPlugin|general|float|mean=0.046875,0.09375,0.140625,0.59375+tol=1e-6||-i A=solid:0.1,0.2,0.3,0.4 -i B=file:pe.pfm+pefin.alpha.pfm -i Mask=none to0=None layerCopy=RGB unpremult=A --window 0,0,64,48"
    "Copy unpremult, NaN alpha|net.sf.openfx.CopyPlugin|general|float|mean=0.1,0.2,0.3,1+tol=1e-6||--nonfinite-inputs -i A=solid:0.1,0.2,0.3,0.4 -i B=file:pe.pfm+penan.alpha.pfm -i Mask=none to0=None layerCopy=RGB unpremult=A --window 0,0,64,48"
    "Copy unpremult, +inf alpha|net.sf.openfx.CopyPlugin|general|float|mean=0.1,0.2,0.3,inf+tol=1e-6||--nonfinite-inputs -i A=solid:0.1,0.2,0.3,0.4 -i B=file:pe.pfm+peinf.alpha.pfm -i Mask=none to0=None layerCopy=RGB unpremult=A --window 0,0,64,48"
    "Copy unpremult, -inf alpha|net.sf.openfx.CopyPlugin|general|float|mean=0.05,0.1,0.15,-inf+tol=1e-6||--nonfinite-inputs -i A=solid:0.1,0.2,0.3,0.4 -i B=file:pe.pfm+peninf.alpha.pfm -i Mask=none to0=None layerCopy=RGB unpremult=A --window 0,0,64,48"
    "Copy unpremult inverted, NaN alpha|net.sf.openfx.CopyPlugin|general|float|mean=0.05,0.1,0.15,1+tol=1e-6||--nonfinite-inputs -i A=solid:0.1,0.2,0.3,0.4 -i B=file:pe.pfm+penan.alpha.pfm -i Mask=none to0=None layerCopy=RGB unpremult=A premultInvert=1 --window 0,0,64,48"
    "Copy unpremult by green|net.sf.openfx.CopyPlugin|general|*|mean=0.06,0.6,0.18,0.24||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none to0=None layerCopy=RGBA unpremult=G"

    # the errors of the reference host: a channel that is not in A, or not in B for unpremult or the mask
    "Copy missing channel|net.sf.openfx.CopyPlugin|general|*|mean=0,0,0,0|error:A has no alpha~Missing input channel|-i A=solid:0.1,0.2,0.3,0.4#rgb -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none to0=R"
    "Copy unpremult missing channel|net.sf.openfx.CopyPlugin|general|*|mean=0,0,0,0|error:B has no alpha~Non-existent channel used for unpremult|-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,1#rgb -i Mask=none unpremult=A"
    "Copy mask missing channel|net.sf.openfx.CopyPlugin|general|*|mean=0,0,0,0|error:B has no alpha~Non-existent channel used for mask|-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,1#rgb -i Mask=none maskChannelInput=A"

    # neither input connected: the default alpha is in neither (B is black RGB), as in the reference (float:
    # hostDemo fails a byte or short render that has no input)
    "Copy nothing connected|net.sf.openfx.CopyPlugin|general|float|mean=0,0,0,0|error:no input~Missing input channel|-i A=none -i B=none -i Mask=none"

    # Range From: B's frame range, A's or the union (hostDemo gives every clip the same range)
    "Copy range from B|net.sf.openfx.CopyPlugin|general|float|timedomain=0,25||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none"
    "Copy range from all|net.sf.openfx.CopyPlugin|general|float|timedomain=0,25||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none rangeFrom=All"
    # Range From's input disconnected: the union of the connected inputs (hostDemo gives every connected input the
    # frames 0-25), never the unconnected input's range, and never the Mask's (Natron#3010)
    "Copy range from B, no B|net.sf.openfx.CopyPlugin|general|float|timedomain=0,25||-i A=solid:0.1,0.2,0.3,0.4 -i B=none -i Mask=none"
    "Copy range from A, no A|net.sf.openfx.CopyPlugin|general|float|timedomain=0,25||-i A=none -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none rangeFrom=A"

    # Metadata From: the premultiplication state of B (hostDemo's solid inputs are unpremultiplied), A's
    # (opaque) or, with All, A's
    "Copy metadata from B|net.sf.openfx.CopyPlugin|general|float|premult=UnPreMultiplied+mean=0.5,0.6,0.7,0.8||-i A=file:diffa.pfm#opaque -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none to0=None"
    "Copy metadata from A|net.sf.openfx.CopyPlugin|general|float|premult=Opaque+mean=0.5,0.6,0.7,0.8||-i A=file:diffa.pfm#opaque -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none to0=None metadataFrom=A"
    "Copy metadata from all|net.sf.openfx.CopyPlugin|general|float|premult=Opaque+mean=0.5,0.6,0.7,0.8||-i A=file:diffa.pfm#opaque -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none to0=None metadataFrom=All"

    # Set BBox to (canonical 96 is pixel 90 at PAR 16/15): the union, also when nothing is copied; B's, A's
    # (B's with A disconnected). The "values" cases (64x48 files, A at 0,0, B at 200,200) check that an
    # input reads 0 outside its own box.
    "Copy bbox Union|net.sf.openfx.CopyPlugin|general|*|notidentity+bounds=0,0,270,288||-i A=rod:0,0,96,96 -i B=rod:192,192,288,288 -i Mask=none --frames 0"
    "Copy bbox Union, nothing copied|net.sf.openfx.CopyPlugin|general|*|notidentity+bounds=0,0,270,288||-i A=rod:0,0,96,96 -i B=rod:192,192,288,288 -i Mask=none to0=None --frames 0"
    "Copy bbox B|net.sf.openfx.CopyPlugin|general|*|notidentity+bounds=180,192,270,288||-i A=rod:0,0,96,96 -i B=rod:192,192,288,288 -i Mask=none bbox=B --frames 0"
    "Copy bbox A|net.sf.openfx.CopyPlugin|general|*|notidentity+bounds=0,0,90,96||-i A=rod:0,0,96,96 -i B=rod:192,192,288,288 -i Mask=none bbox=A --frames 0"
    "Copy bbox A, A none|net.sf.openfx.CopyPlugin|general|*|identity+bounds=180,192,270,288||-i A=none -i B=rod:192,192,288,288 -i Mask=none bbox=A --frames 0"
    "Copy bbox Union, B none|net.sf.openfx.CopyPlugin|general|*|bounds=0,0,90,96||-i A=rod:0,0,96,96 -i B=none -i Mask=none --frames 0"
    "Copy bbox Union, values|net.sf.openfx.CopyPlugin|general|float|bounds=0,0,264,248+tol=1e-3+mean=0.02346,0.02346,0.01173,0.04692||-i A=file:diffa.pfm@0,0 -i B=file:diffb.pfm@200,200 -i Mask=none --frames 0"
    "Copy bbox B, values|net.sf.openfx.CopyPlugin|general|float|bounds=200,200,264,248+mean=0.5,0.5,0.25,0||-i A=file:diffa.pfm@0,0 -i B=file:diffb.pfm@200,200 -i Mask=none bbox=B --frames 0"
    "Copy bbox A, values|net.sf.openfx.CopyPlugin|general|float|bounds=0,0,64,48+mean=0,0,0,1||-i A=file:diffa.pfm@0,0 -i B=file:diffb.pfm@200,200 -i Mask=none bbox=A --frames 0"

    # a multiplane host (hostDemo --multiplane renders the color layer): the Copy and To menus list
    # the channels of the layers of A and of B (by label), Layer Copy Layer the layers of A
    "Copy multiplane default|net.sf.openfx.CopyPlugin|general|float|notidentity+mean=0.5,0.6,0.7,0.4||--multiplane -i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none"
    "Copy multiplane, another layer into alpha|net.sf.openfx.CopyPlugin|general|float|notidentity+mean=0.5,0.6,0.7,0.25||--multiplane -i A=solid:0.1,0.2,0.3,0.4 -i A@BackMotionVector=solid:0.25,0.75,0,0 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none -s from0=Backward.U"
    "Copy multiplane, A lacks the layer|net.sf.openfx.CopyPlugin|general|float|mean=0,0,0,0|error:A has no backward motion~Missing input channel|--multiplane -i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none -s from0=Backward.U"

    # writing another layer leaves the color layer as B has it, but is not an identity
    "Copy multiplane, alpha into another layer|net.sf.openfx.CopyPlugin|general|float|notidentity+mean=0.5,0.6,0.7,0.8||--multiplane -i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i B@BackMotionVector=solid:0.25,0.75,0,0 -i Mask=none -s to0=Backward.U"
    "Copy multiplane, Layer Copy Layer|net.sf.openfx.CopyPlugin|general|float|notidentity+mean=0.5,0.6,0.7,0.4||--multiplane -i A=solid:0.1,0.2,0.3,0.4 -i A@BackMotionVector=solid:0.25,0.75,0,0 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none -s layerCopyLayer=Backward.Motion"

    # (Un)premult and Mask From B by a channel of another layer of B (U is 0.5)
    "Copy multiplane, unpremult by another layer|net.sf.openfx.CopyPlugin|general|float|notidentity+mean=0.05,0.1,0.15,0.8||--multiplane -i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i B@BackMotionVector=solid:0.5,0.75,0,0 -i Mask=none -s to0=Color.R -s from0=Color.R layerCopy=RGB -s unpremult=Backward.U"
    "Copy multiplane, mask from another layer|net.sf.openfx.CopyPlugin|general|float|notidentity+mean=0.3,0.4,0.5,0.6||--multiplane -i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i B@BackMotionVector=solid:0.5,0.75,0,0 -i Mask=none -s to0=Color.R -s from0=Color.R layerCopy=RGBA -s maskChannelInput=Backward.U"
    "Copy multiplane, unpremult by a layer B lacks|net.sf.openfx.CopyPlugin|general|float|mean=0,0,0,0|error:B has no backward motion~Non-existent channel used for unpremult|--multiplane -i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none -s unpremult=Backward.U"

    # A disconnected: another layer of B into alpha
    "Copy multiplane, A none, B's other layer into alpha|net.sf.openfx.CopyPlugin|general|float|notidentity+mean=0.5,0.6,0.7,0.25||--multiplane -i A=none -i B=solid:0.5,0.6,0.7,0.8 -i B@BackMotionVector=solid:0.25,0.75,0,0 -i Mask=none -s from0=Backward.U"
)
