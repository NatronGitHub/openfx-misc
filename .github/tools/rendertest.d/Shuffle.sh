# shellcheck shell=bash
# The renders of Shuffle, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Shuffle (version 4 unless -m) swaps R and B (outputR=8: B.b, outputB=6:
    # B.r; 0-3: A.r-A.a, 6-9: B.r-B.a). After the first test, the A and B
    # inputs differ, so that reading A for B (or B for A) fails.
    "Shuffle|net.sf.openfx.ShufflePlugin|general|*|mean=0.75,0.5,0.25,1||-i A=solid:0.25,0.5,0.75,1 -i B=solid:0.25,0.5,0.75,1 outputR=8 outputB=6"
    "Shuffle B|net.sf.openfx.ShufflePlugin|general|float|mean=0.75,0.5,0.25,1||-i A=ramp -i B=solid:0.25,0.5,0.75,1 outputR=8 outputB=6"
    "Shuffle RGB|net.sf.openfx.ShufflePlugin|general|*|comps=RGB+mean=0.75,0.5,0.25||--components rgba,rgb,alpha -i A=solid:0.25,0.5,0.75,1 -i B=solid:0.25,0.5,0.75,1 outputR=8 outputB=6 outputComponents=RGB"

    # the default: the B input (identity)
    "Shuffle default|net.sf.openfx.ShufflePlugin|general|*|multipar=false+mean=0.5,0.6,0.7,0.8||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8"
    "Shuffle A and B|net.sf.openfx.ShufflePlugin|general|*|mean=0.3,0.6,0.1,0.8||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 outputR=2 outputG=7 outputB=0 outputA=9"

    # B (the default input) disconnected: A gives the depth of the images
    "Shuffle B none|net.sf.openfx.ShufflePlugin|general|*|mean=0.3,0.2,0.1,0.4||-i A=solid:0.1,0.2,0.3,0.4 -i B=none outputR=2 outputG=1 outputB=0 outputA=3"

    # The bounding box (canonical 96 is pixel 90 at PAR 16/15): in version 4 it has B when B is connected, even
    # if every channel is read from A (0 to 3: A.r to A.a) or only constants (5: 1), also in the filter
    # context; B disconnected: A's (an identity on A). Versions 2 and 3 keep the box of the inputs that are
    # read: by default, version 2 reads A, and version 3 reads B, which it swaps with A on hosts without the
    # multiplane suites, so both are an identity on A; reading only A's channels in another order (not an
    # identity) gives the box of the input read, without the other one: A in version 2, B in version 3, whose A
    # channels read B on these hosts (issue #716).
    "Shuffle bbox, all from A|net.sf.openfx.ShufflePlugin|general|*|notidentity+bounds=0,0,270,288||-i A=rod:0,0,96,96 -i B=rod:192,192,288,288 outputR=0 outputG=1 outputB=2 outputA=3 --frames 0"
    "Shuffle bbox, all from A, B none|net.sf.openfx.ShufflePlugin|general|*|identity+bounds=0,0,90,96||-i A=rod:0,0,96,96 -i B=none outputR=0 outputG=1 outputB=2 outputA=3 --frames 0"
    "Shuffle bbox, constant outputs|net.sf.openfx.ShufflePlugin|general|*|notidentity+bounds=180,192,270,288||-i A=rod:0,0,96,96 -i B=rod:192,192,288,288 outputR=5 outputG=5 outputB=5 outputA=5 --frames 0"
    "Shuffle filter bbox, constant outputs|net.sf.openfx.ShufflePlugin|filter|*|notidentity+bounds=180,192,270,288||-i Source=rod:192,192,288,288 outputR=5 outputG=5 outputB=5 outputA=5 --frames 0"
    "Shuffle 2 bbox, all from A|net.sf.openfx.ShufflePlugin|general|*|identity+bounds=0,0,90,96||-m 2 -i A=rod:0,0,96,96 -i B=rod:192,192,288,288 --frames 0"
    "Shuffle 3 bbox, all from A|net.sf.openfx.ShufflePlugin|general|*|identity+bounds=0,0,90,96||-m 3 -i A=rod:0,0,96,96 -i B=rod:192,192,288,288 --frames 0"
    "Shuffle 2 bbox, A swizzled|net.sf.openfx.ShufflePlugin|general|*|notidentity+bounds=0,0,90,96||-m 2 -i A=rod:0,0,96,96 -i B=rod:192,192,288,288 outputR=1 outputG=0 outputB=2 outputA=3 --frames 0"
    "Shuffle 3 bbox, A swizzled|net.sf.openfx.ShufflePlugin|general|*|notidentity+bounds=180,192,270,288||-m 3 -i A=rod:0,0,96,96 -i B=rod:192,192,288,288 outputR=1 outputG=0 outputB=2 outputA=3 --frames 0"
    # Version 3 with only one input connected (issue #716): its channels that read that input (the B channels
    # read A, and the A channels B, on these hosts) give the output its box and pixels; it was empty
    "Shuffle 3 A only|net.sf.openfx.ShufflePlugin|general|*|identity+mean=0.1,0.2,0.3,0.4||-m 3 -i A=solid:0.1,0.2,0.3,0.4 -i B=none"
    "Shuffle 3 B only, A channels|net.sf.openfx.ShufflePlugin|general|*|identity+mean=0.5,0.6,0.7,0.8||-m 3 -i A=none -i B=solid:0.5,0.6,0.7,0.8 outputR=0 outputG=1 outputB=2 outputA=3"
    "Shuffle 3 bbox, A only|net.sf.openfx.ShufflePlugin|general|*|identity+bounds=0,0,90,96||-m 3 -i A=rod:0,0,96,96 -i B=none --frames 0"
    "Shuffle multiplane bbox, all from A|net.sf.openfx.ShufflePlugin|general|float|notidentity+bounds=0,0,270,288||--multiplane -i A=rod:0,0,96,96 -i B=rod:192,192,288,288 -s outputR=A.Color.R -s outputG=A.Color.G -s outputB=A.Color.B -s outputA=A.Color.A --frames 0"

    # Shuffle 3 swaps A and B on hosts without the multiplane suites: kept, so
    # that version 3 projects render the same
    "Shuffle 3 A and B|net.sf.openfx.ShufflePlugin|general|*|mean=0.7,0.2,0.5,0.4||-m 3 -i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 outputR=2 outputG=7 outputB=0 outputA=9"
    # version 3, B disconnected, every channel an A channel, which reads B on these hosts: the output is empty
    # (no input that a channel reads is connected; it had A's box, issue #716), and hostDemo reports an empty
    # region of definition as a failed render
    "Shuffle 3 B none|net.sf.openfx.ShufflePlugin|general|*|mean=0,0,0,0|error:empty output~render failed|-m 3 -i A=solid:0.1,0.2,0.3,0.4 -i B=none outputR=2 outputG=1 outputB=0 outputA=3"
    "Shuffle 2 A and B|net.sf.openfx.ShufflePlugin|general|*|mean=0.3,0.6,0.1,0.8||-m 2 -i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 outputR=2 outputG=7 outputB=0 outputA=9"
    "Shuffle 3 default|net.sf.openfx.ShufflePlugin|general|float|mean=0.1,0.2,0.3,0.4||-m 3 -i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8"

    # the filter context: the A and B channels both read Source (so these tests
    # cannot detect an A/B swap). The Output components are those of Source
    # (RGBA in hostDemo), whatever outputComponents (1: RGB).
    "Shuffle filter|net.sf.openfx.ShufflePlugin|filter|*|mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1"
    "Shuffle filter swap|net.sf.openfx.ShufflePlugin|filter|*|mean=0.75,0.5,0.25,1||-i Source=solid:0.25,0.5,0.75,1 outputR=8 outputB=6"
    "Shuffle 3 filter|net.sf.openfx.ShufflePlugin|filter|float|mean=0.75,0.5,0.25,1||-m 3 -i Source=solid:0.25,0.5,0.75,1 outputR=8 outputB=6"
    "Shuffle 2 filter|net.sf.openfx.ShufflePlugin|filter|float|mean=0.75,0.5,0.25,1||-m 2 -i Source=solid:0.25,0.5,0.75,1 outputR=2 outputB=0"
    "Shuffle filter comps|net.sf.openfx.ShufflePlugin|filter|*|comps=RGBA+mean=0.75,0.5,0.25,1||-i Source=solid:0.25,0.5,0.75,1 outputComponents=1 outputR=8 outputB=6"

    # a multiplane host (hostDemo --multiplane, openfx#331; the menus list the channels by label).
    # hostDemo is a multiplane host without Natron's extension (kFnOfxImageEffectPropMultiPlanar
    # only): the channel menus list all the planes of A, then of B, so index 6 is A.DisparityRight.X;
    # Shuffle 4 finds its defaults by label (#405), the other tests set them by label.
    # The defaults are B's color channels:
    "Shuffle multiplane default|net.sf.openfx.ShufflePlugin|general|float|mean=0.1,0.2,0.3,0.4||--multiplane -i A=solid:0.5,0.6,0.7,0.8 -i B=solid:0.1,0.2,0.3,0.4"

    # an Alpha output with the defaults: B's alpha, not an identity of the RGBA input B (it was:
    # R, G and B, which an Alpha output does not get, were checked too)
    "Shuffle multiplane Alpha output|net.sf.openfx.ShufflePlugin|general|float|notidentity+comps=Alpha+mean=0.4||--multiplane -i A=solid:0.5,0.6,0.7,0.8 -i B=solid:0.1,0.2,0.3,0.4 outputComponents=Alpha"

    # Shuffle 3 keeps the fixed indices: R 6 A.DisparityRight.X, G 7 A.DisparityRight.Y (A has no disparity: 0),
    # B 8 A.Backward.U, A 9 A.Backward.V (A's backward motion vectors)
    "Shuffle 3 multiplane default|net.sf.openfx.ShufflePlugin|general|float|mean=0,0,0.25,0.75||-m 3 --multiplane -i A=solid:0.5,0.6,0.7,0.8 -i A@BackMotionVector=solid:0.25,0.75,0,0 -i B=solid:0.1,0.2,0.3,0.4"

    # R, G, B from B's color plane and A from another plane (B's backward motion vectors, whose U
    # is the first value of the solid) is not an identity of B: the alpha is that channel (#268)
    "Shuffle multiplane A from another plane|net.sf.openfx.ShufflePlugin|general|float|notidentity+mean=0.1,0.2,0.3,0.25||--multiplane -i A=solid:0.5,0.6,0.7,0.8 -i B=solid:0.1,0.2,0.3,0.4 -i B@BackMotionVector=solid:0.25,0.75,0,0 -s outputR=B.Color.R -s outputG=B.Color.G -s outputB=B.Color.B -s outputA=B.Backward.U"

    # R, G, B from an RGB input (B, #rgb: openfx#330) and A from an Alpha-only input (A, #alpha:
    # hostDemo makes all four channels the solid's alpha, 0.4, so the distinct R, G, B values must
    # not show): the output alpha is that of A. Regression guards for the #375 scenario only: the
    # #375 bug (the alpha was 1) shows on Natron (NatronRenderer results in #375), not in hostDemo,
    # which has no dynamic choices: its output plane is SupportExt's hard-coded RGBA plane, which
    # the old test already handled. The second case (no multiplane suites, outputA=3 is A.a) never
    # used that code path.
    "Shuffle multiplane alpha-only A|net.sf.openfx.ShufflePlugin|general|float|notidentity+comps=RGBA+mean=0.1,0.2,0.3,0.4||--multiplane -i A=solid:0.9,0.8,0.7,0.4#alpha -i B=solid:0.1,0.2,0.3,1#rgb -s outputR=B.Color.R -s outputG=B.Color.G -s outputB=B.Color.B -s outputA=A.Color.A"
    "Shuffle alpha-only A|net.sf.openfx.ShufflePlugin|general|*|notidentity+comps=RGBA+mean=0.1,0.2,0.3,0.4||-i A=solid:0.9,0.8,0.7,0.4#alpha -i B=solid:0.1,0.2,0.3,1#rgb outputA=3"

    # a disconnected input reads 0 in every channel, alpha included, as the OFX spec says of a
    # missing image (black and transparent) (#504, SupportExt #326): the alpha from the disconnected
    # B, or the colour from the disconnected A, is 0 (it was 1 for the alpha on multiplane hosts), in
    # version 4 and in the obsolete versions 3 and 2
    "Shuffle multiplane B none, alpha from B|net.sf.openfx.ShufflePlugin|general|float|mean=0.1,0.2,0.3,0||--multiplane -i A=solid:0.1,0.2,0.3,0.4 -i B=none -s outputR=A.Color.R -s outputG=A.Color.G -s outputB=A.Color.B -s outputA=B.Color.A"
    "Shuffle 3 multiplane B none, alpha from B|net.sf.openfx.ShufflePlugin|general|float|mean=0.1,0.2,0.3,0||-m 3 --multiplane -i A=solid:0.1,0.2,0.3,0.4 -i B=none -s outputR=A.Color.R -s outputG=A.Color.G -s outputB=A.Color.B -s outputA=B.Color.A"
    "Shuffle 2 multiplane B none, alpha from B|net.sf.openfx.ShufflePlugin|general|float|mean=0.1,0.2,0.3,0||-m 2 --multiplane -i A=solid:0.1,0.2,0.3,0.4 -i B=none -s outputR=A.Color.R -s outputG=A.Color.G -s outputB=A.Color.B -s outputA=B.Color.A"
    "Shuffle multiplane A none, colour from A|net.sf.openfx.ShufflePlugin|general|float|mean=0,0,0,0.8||--multiplane -i A=none -i B=solid:0.5,0.6,0.7,0.8 -s outputR=A.Color.R -s outputG=A.Color.G -s outputB=A.Color.B -s outputA=B.Color.A"
    "Shuffle multiplane A none, alpha from A|net.sf.openfx.ShufflePlugin|general|float|mean=0.5,0.6,0.7,0||--multiplane -i A=none -i B=solid:0.5,0.6,0.7,0.8 -s outputA=A.Color.A"

    # The time domain in the general context (Natron#3010): from version 3, where A and B are both optional, the
    # union of the connected inputs' frame ranges (hostDemo gives every connected input the frames 0-25); in versions
    # 1 and 2, A is mandatory, and the host's default (A's frame range) applies (with no input connected, or only an
    # input that no channel reads, the output is empty, and rendertest checks only rendered cases)
    "Shuffle range, A only|net.sf.openfx.ShufflePlugin|general|float|timedomain=0,25||-i A=ramp -i B=none outputR=0 outputG=1 outputB=2 outputA=3 --frames 0"
    "Shuffle range, B only|net.sf.openfx.ShufflePlugin|general|float|timedomain=0,25||-i A=none -i B=ramp --frames 0"
    "Shuffle 3 range, A and B|net.sf.openfx.ShufflePlugin|general|float|timedomain=0,25||-m 3 -i A=ramp -i B=ramp --frames 0"
    "Shuffle 2 range, A and B (host default)|net.sf.openfx.ShufflePlugin|general|float|timedomain=default||-m 2 -i A=ramp -i B=ramp --frames 0"
    "Shuffle 1 range, A and B (host default)|net.sf.openfx.ShufflePlugin|general|float|timedomain=default||-m 1 -i A=ramp -i B=ramp --frames 0"
    "Shuffle range, filter context (host default)|net.sf.openfx.ShufflePlugin|filter|float|timedomain=default||-i Source=ramp --frames 0"

    # With the multiplane suites, Color.R of an Alpha-only input (SupportExt#465): its alpha in versions 2 and
    # 3, as in Natron 2.5.0, whose projects load them; 0 in version 4, since the input has no red. G and B are 0
    # and A is the alpha in every version. The channels are set by label (version 3's defaults are fixed indices,
    # issue #405), from the Alpha-only input, the default one (A in version 2, B after), the other disconnected.
    "Shuffle 2 multiplane alpha-only R is alpha|net.sf.openfx.ShufflePlugin|general|float|comps=RGBA+mean=0.3,0,0,0.3||-m 2 --multiplane -i A=solid:0.9,0.8,0.7,0.3#alpha -i B=none outputComponents=RGBA -s outputR=A.Color.R -s outputG=A.Color.G -s outputB=A.Color.B -s outputA=A.Color.A"
    "Shuffle 3 multiplane alpha-only R is alpha|net.sf.openfx.ShufflePlugin|general|float|comps=RGBA+mean=0.3,0,0,0.3||-m 3 --multiplane -i A=none -i B=solid:0.9,0.8,0.7,0.3#alpha outputComponents=RGBA -s outputR=B.Color.R -s outputG=B.Color.G -s outputB=B.Color.B -s outputA=B.Color.A"
    "Shuffle multiplane alpha-only R is 0|net.sf.openfx.ShufflePlugin|general|float|comps=RGBA+mean=0,0,0,0.3||--multiplane -i A=none -i B=solid:0.9,0.8,0.7,0.3#alpha outputComponents=RGBA -s outputR=B.Color.R -s outputG=B.Color.G -s outputB=B.Color.B -s outputA=B.Color.A"
)
