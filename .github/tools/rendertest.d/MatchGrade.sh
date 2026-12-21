# shellcheck shell=bash
# The renders of MatchGrade, sourced by rendertest.sh (see the format of its test list there).
#
# The inputs are rendertest.sh's 64x48 mg*.pfm files: mgsrc (pseudo-random colours, means 0.49981,
# 0.49969, 0.50016), its grades mggain (the gain 1.5, 1, 0.7) and mgpow (1.1 x^1.2), a different clip
# mgother (means 0.37149, 0.37136, 0.37182) and the alpha mghalf (1 on the left half); mgtex and
# mgshift (128x96) for Align. Each analysis is pressed at t=0 (--frames 0), with the Source reference
# frame 0 (addSourceRefFrame, and addTargetRefFrame in Match Different Clip). The CDL values are those
# of the fit on the trusted nodes (MatchGrade.md, section 8): with 3072 pixels at LUT Resolution 32,
# few nodes are trusted, and their means sit off the node positions, so a pure gain fits within about
# 1e-3, not exactly.
_mg="-i Source=file:mgsrc.pfm -i Target=file:mggain.pfm"
_mgdiff="-i Source=file:mgsrc.pfm -i Target=file:mgother.pfm"
tests+=(
    # before any analysis: the Source, unchanged (an identity), and the CDL at its defaults
    "MatchGrade before analysis|net.sf.openfx.MatchGrade|general|float|identity+mean=0.49981,0.49969,0.50016,1+tol=1e-5+value:slope=1,1,1+value:offset=0,0,0+value:power=1,1,1||$_mg --frames 0"
    # Output Source and Target show the inputs
    "MatchGrade output Source|net.sf.openfx.MatchGrade|general|float|mean=0.49981,0.49969,0.50016,1+tol=1e-5||$_mg output=1 --frames 0"
    "MatchGrade output Target|net.sf.openfx.MatchGrade|general|float|mean=0.74971,0.49969,0.35011,1+tol=1e-5||$_mg output=2 --frames 0"
    # Match Graded Source on a gain: the 3D LUT renders the gain (the Target's means), the CDL fits it
    "MatchGrade graded gain 3D LUT|net.sf.openfx.MatchGrade|general|float|mean=0.74971,0.49969,0.35011,1+tol=2e-4+value:prelutUsed=Linear||$_mg -s addSourceRefFrame -s analyzeRefFrames --frames 0"
    # at the integer depths, the output is clipped to [0, 1]: red, 1.5 x, is 1 above x = 2/3
    "MatchGrade graded gain 3D LUT integer|net.sf.openfx.MatchGrade|general|byte short|mean=0.6827,0.4997,0.3501,1+tol=2e-3||$_mg -s addSourceRefFrame -s analyzeRefFrames --frames 0"
    "MatchGrade graded gain CDL|net.sf.openfx.MatchGrade|general|float|mean=0.74753,0.49969,0.34882,1+tol=2e-4+value:slope=1.49812,0.999922,0.699934+value:offset=-0.00113766,3.24909e-05,-0.00126841+value:power=1.00131,0.999943,0.999844+value:saturation=1.0002||$_mg -s addSourceRefFrame -s analyzeRefFrames transform=1 --frames 0"
    # a power grade with the linear and the log pre-LUT: the CDL finds slope 1.1 and power 1.2 within
    # the fit's bias on these few nodes
    "MatchGrade graded power CDL|net.sf.openfx.MatchGrade|general|float|mean=0.4948,0.49511,0.49622,1+tol=2e-4+value:slope=1.0795,1.08325,1.08565+value:power=1.20203,1.19701,1.19494||-i Source=file:mgsrc.pfm -i Target=file:mgpow.pfm -s addSourceRefFrame -s analyzeRefFrames transform=1 --frames 0"
    "MatchGrade graded power log pre-LUT|net.sf.openfx.MatchGrade|general|float|mean=0.49518,0.49506,0.4956,1+tol=2e-4+value:prelutUsed=Logarithmic+value:power=1.19324,1.19367,1.19189||-i Source=file:mgsrc.pfm -i Target=file:mgpow.pfm prelut=2 -s addSourceRefFrame -s analyzeRefFrames --frames 0"
    # a locked power of (1, 1.2, 1), mixed values, and Recalculate CDL: the other terms are refitted, the
    # power stays
    "MatchGrade locked power recalculate|net.sf.openfx.MatchGrade|general|float|mean=0.49464,0.4951,0.49558,1+tol=2e-4+value:power=1,1.2,1+value:slope=1.1434,1.08485,1.1422||-i Source=file:mgsrc.pfm -i Target=file:mgpow.pfm -s addSourceRefFrame -s analyzeRefFrames lockPower=1 power=1,1.2,1 -s calculateCDL transform=1 --frames 0"
    # every power locked at 1 (the fit's other clamp state): slope, offset and saturation fit the
    # power grade alone
    "MatchGrade locked power 1 recalculate|net.sf.openfx.MatchGrade|general|float|mean=0.495,0.49519,0.49668,1+tol=2e-4+value:power=1,1,1+value:slope=1.12869,1.1283,1.12127+value:offset=-0.0691275,-0.068611,-0.0641456+value:saturation=1.00437||-i Source=file:mgsrc.pfm -i Target=file:mgpow.pfm -s addSourceRefFrame -s analyzeRefFrames lockPower=1 power=1,1,1 -s calculateCDL transform=1 --frames 0"
    # the Alpha mask: the right half (alpha 0) is analysed and graded by neither the analysis nor the
    # application; the left half gets the gain
    "MatchGrade graded gain Alpha mask|net.sf.openfx.MatchGrade|general|float|mean=0.62468,0.49969,0.42506,0.5+tol=2e-4+value:slope=1.49842,0.999827,0.699877||-i Source=file:mgsrc.pfm+mghalf.pfm -i Target=file:mggain.pfm mask=1 -s addSourceRefFrame -s analyzeRefFrames --frames 0"
    # Auto-analyze Per Frame: the rendered frame's own grade
    "MatchGrade per frame|net.sf.openfx.MatchGrade|general|float|mean=0.74971,0.49969,0.35011,1+tol=2e-4||$_mg analysisType=1 --frames 0"
    # Match Different Clip and its Pitié variant move the Source's distribution to the Target's
    "MatchGrade different clip|net.sf.openfx.MatchGrade|general|float|mean=0.37195,0.37221,0.37216,1+tol=2e-4+value:prelutUsed=Linear||$_mgdiff matchGradeTask=1 -s addSourceRefFrame -s addTargetRefFrame -s analyzeRefFrames --frames 0"
    "MatchGrade different clip Pitie|net.sf.openfx.MatchGrade|general|float|mean=0.37144,0.3724,0.3734,1+tol=2e-4+value:prelutUsed=Logarithmic||$_mgdiff matchGradeTask=2 -s addSourceRefFrame -s addTargetRefFrame -s analyzeRefFrames --frames 0"
    # an empty selection: Inverted Alpha selects no pixel of the opaque Target, the grade is the identity
    "MatchGrade different clip empty selection|net.sf.openfx.MatchGrade|general|float|mean=0.49981,0.49969,0.50016,0.5+tol=1e-5+value:slope=1,1,1||-i Source=file:mgsrc.pfm+mghalf.pfm -i Target=file:mggain.pfm matchGradeTask=1 mask=2 -s addSourceRefFrame -s addTargetRefFrame -s analyzeRefFrames --frames 0"
    # Write a .csp, then Import it back: the same table and CDL (a LUT Resolution changed in between
    # does not matter: the file holds its own)
    "MatchGrade write and import csp|net.sf.openfx.MatchGrade|general|float|mean=0.74971,0.49969,0.35011,1+tol=2e-4+value:slope=1.49812,0.999922,0.699934||$_mg -s addSourceRefFrame -s analyzeRefFrames outfile=mgrt.csp -s writelut lutres=16 importFile=mgrt.csp -s importLut --frames 0"
    # Align Target to Source: mgshift is mgtex moved by (3, 2) pixels, (3.2, 2) in canonical
    # coordinates at hostDemo's PAR of 16/15; the estimate is within 1e-3 of it
    "MatchGrade align|net.sf.openfx.MatchGrade|general|float|value:alignTranslation=-3.19967,-2.00077+value:alignScale=0.999988,1.00002||-i Source=file:mgtex.pfm -i Target=file:mgshift.pfm -s alignTargetToSource --frames 0"
    # the Output has the components and premultiplication of the clip it shows, so that the Target never
    # changes the output's format: an RGB Source with an RGBA Target renders RGB and opaque (the host's
    # default would be RGBA, "RGBA if any of the inputs is RGBA", and the RGB Source failed the render),
    # with the same grade as the RGBA Source's; Output Target shows the Target as it is, RGBA or RGB
    # (opaque, not the Source's premultiplication)
    "MatchGrade RGB Source, RGBA Target|net.sf.openfx.MatchGrade|general|float|comps=RGB+premult=Opaque+mean=0.74971,0.49969,0.35011+tol=2e-4+clipprefs=output||--components rgba,rgb,alpha -i Source=file:mgsrc.pfm#rgb -i Target=file:mggain.pfm -s addSourceRefFrame -s analyzeRefFrames --frames 0"
    "MatchGrade output Target, RGB Source, RGBA Target|net.sf.openfx.MatchGrade|general|float|identity+comps=RGBA+premult=UnPreMultiplied+mean=0.74971,0.49969,0.35011,1+tol=1e-5||--components rgba,rgb,alpha -i Source=file:mgsrc.pfm#rgb -i Target=file:mggain.pfm output=2 --frames 0"
    "MatchGrade output Target, RGBA Source, RGB Target|net.sf.openfx.MatchGrade|general|float|identity+comps=RGB+premult=Opaque+mean=0.74971,0.49969,0.35011+tol=1e-5||--components rgba,rgb,alpha -i Source=file:mgsrc.pfm -i Target=file:mggain.pfm#rgb output=2 --frames 0"
    # A host that keeps the output's components (hostDemo --keep-components=output) leaves the Output RGBA
    # ("RGBA if any of the inputs is RGBA") with the RGB Source: the Matched render converts the Source
    # (alpha 1) and grades it as an RGBA Source, with the table or the CDL (it failed the render)
    "MatchGrade unremapped output, RGB Source, RGBA Target|net.sf.openfx.MatchGrade|general|float|comps=RGBA+mean=0.74971,0.49969,0.35011,1+tol=2e-4||--keep-components=output --components rgba,rgb,alpha -i Source=file:mgsrc.pfm#rgb -i Target=file:mggain.pfm -s addSourceRefFrame -s analyzeRefFrames --frames 0"
    "MatchGrade unremapped output CDL, RGB Source, RGBA Target|net.sf.openfx.MatchGrade|general|float|comps=RGBA+mean=0.74753,0.49969,0.34882,1+tol=2e-4||--keep-components=output --components rgba,rgb,alpha -i Source=file:mgsrc.pfm#rgb -i Target=file:mggain.pfm -s addSourceRefFrame -s analyzeRefFrames transform=1 --frames 0"
)
unset _mg _mgdiff
