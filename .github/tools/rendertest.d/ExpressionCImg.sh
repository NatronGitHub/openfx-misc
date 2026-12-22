# shellcheck shell=bash
# The renders of ExpressionCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # CImg fixes that openfx-gmic's patches of CImg 4.0.7 backported, upstream since CImg 4.0.8.
    # A math parser macro whose body ends with an argument (GreycLab/CImg#496: read past the end
    # of the body).
    "CImgExpression macro|net.sf.cimg.CImgExpression|filter|float|mean=0.5,0.5,0.5,0.5||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=f(a)=0.25+a;f(0.25)"

    # J() with linear interpolation and periodic boundaries, and cubic and Neumann, 500 pixels
    # below the image: the Source values; cubic and Dirichlet, half a pixel right: zero, except in
    # the top 76 rows (GreycLab/CImg#498; without the fix, a segmentation fault)
    "CImgExpression J periodic|net.sf.cimg.CImgExpression|filter|float|mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=J(0,-500,0,1,2)"
    "CImgExpression J Neumann|net.sf.cimg.CImgExpression|filter|float|mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=J(0,-500,0,2,1)"
    "CImgExpression J Dirichlet|net.sf.cimg.CImgExpression|filter|float|mean=0.033,0.066,0.099,0.132||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=J(0.5,-500,0,2,0)"

    # #297: X and Y are the pixel coordinates in the full-size image, at any render scale and wherever the
    # processed region starts (x and y are buffer indices at the render scale). Pixel centres map to pixel
    # centres: at scale 0.5, X=2x+0.5, so the mean of X/720 on the 360 columns is 359.5/720, and of Y/576
    # on the 288 rows 287.5/576, as at scale 1 (x/720 would give 179.5/720). The expression also gives
    # alpha (c=3: Y).
    "CImgExpression X Y scale 0.5|net.sf.cimg.CImgExpression|filter|float|mean=0.499306,0.499132,0.499306,0.499132+tol=0.0001||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=if(c%2,Y/576,X/720) --scale 0.5"
    "CImgExpression X Y|net.sf.cimg.CImgExpression|filter|float|mean=0.499306,0.499132,0.499306,0.499132+tol=0.0001||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=if(c%2,Y/576,X/720)"

    # an input whose RoD starts at 100,50 (the 64x48 autocrop.pfm, opaque): CImgExpression does not
    # support multi-resolution, so hostDemo pads its input to the 720x576 project (openfx #359; with
    # --ofx11 too, where no clip has another size than the project): X and Y cover the project, and
    # the means of X/1000 and Y/1000 are 359.5/1000 and 287.5/1000 (an unpadded input would give
    # 131.5/1000 and 73.5/1000). CImgFilter's path for an input RoD that does not start at 0,0 (x1 != 0,
    # without multi-resolution) is no longer reachable with hostDemo.
    "CImgExpression X Y offset, padded|net.sf.cimg.CImgExpression|filter|float|mean=0.3595,0.2875,0.3595,0.2875+tol=0.0001||-i Source=file:autocrop.pfm@100,50 -i Mask=none expression=if(c%2,Y/1000,X/1000)"

    # an expression that defines its own X keeps it: no scalar X in front of a vector X (the
    # arguments are split on spaces, so "const X" cannot be given here)
    "CImgExpression vector X|net.sf.cimg.CImgExpression|filter|float|mean=0.5,0.5,0.5,0.5||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=X=[0.5,0.25];X[0]"

    # the '*' (parallel evaluation) prefix stays the first character of the expression
    "CImgExpression * prefix|net.sf.cimg.CImgExpression|filter|float|mean=0.5,0.5,0.5,0.5||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=*0.5"

    # Math parser fixes that openfx-gmic's patches of CImg 4.0.8 backported, upstream since CImg
    # 4.1.0. '+', '-', '*' and '/' fused with the last opcode of an operand that is an assignment,
    # and so rewrote the variable (openfx-gmic#232, GreycLab/CImg#502, #508): y must be 2x (mean 719
    # on the 720 columns; NaN with the bug), 2i (i with it), and i/2 (i with it)
    "CImgExpression assign in + operand|net.sf.cimg.CImgExpression|filter|float|mean=719,719,719,719||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=z=1+(y=x*2);y"
    "CImgExpression assign in - operand|net.sf.cimg.CImgExpression|filter|float|mean=0.5,1,1.5,2||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=z=1-(y=i*2);y"
    "CImgExpression assign in * operand|net.sf.cimg.CImgExpression|filter|float|mean=0.125,0.25,0.375,0.5||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=z=2*(y=i/2);y"
    "CImgExpression assign in / operand|net.sf.cimg.CImgExpression|filter|float|mean=0.125,0.25,0.375,0.5||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=z=(y=i/2)/3;y"

    # openfx-gmic#245 (GreycLab/CImg#505, #511): '(V)=f(V,...)' wrote into V while f() read it
    # (2,2,4,4 instead of 2,1,4,3), and '(A)=B' after 'B=sort(A)' took B's slot (size 0 instead of 3)
    "CImgExpression (V)= aliasing|net.sf.cimg.CImgExpression|filter|float|mean=0.5,0.25,1,0.75||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=A=[1,2,3,4];B=[0,1,1,0];(A)=mul(A,B,2);A[c]/4"
    "CImgExpression (V)= in place|net.sf.cimg.CImgExpression|filter|float|mean=0.75,0.75,0.75,0.75||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=A=[3,1,2];B=sort(A);(A)=B;size(B)/4"

    # openfx-gmic#246 (GreycLab/CImg#512): same() of two N-value vectors wrote its result into slot
    # N, which may be a live temporary: sin(1) + 1 (2 with the bug). The issue's vector36 is
    # slot 36 in a bare CImg parser; CImgExpression first defines T and K (X and Y only when used),
    # so a is slot 37 and sin(a) slot 38: vector38. T and K must stay small integers (render time 0,
    # scale 1), or they take constant slots and the case no longer reaches the bug
    "CImgExpression same() result slot|net.sf.cimg.CImgExpression|filter|float|mean=1.841471,1.841471,1.841471,1.841471+tol=0.0001||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=a=1;sin(a)+same(vector38(a),vector38(a))"

    # CImg 4.1.1 (https://github.com/GreycLab/CImg/issues/513): in a string literal, \x not followed
    # by a hex digit gives x (120/255); CImg 4.1.0 gave the next character twice, the first one
    # lowercased ('\xG' was "gG": 103/255)
    "CImgExpression string \\x without hex digits|net.sf.cimg.CImgExpression|filter|float|mean=0.470588,0.470588,0.470588,0.470588+tol=0.0001||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=s='\\xG';s[0]/255"

    # equalize() of the math parser (#586, https://github.com/GreycLab/CImg/issues/516): a NaN value is left
    # unchanged (CImg 4.1.1 converted it to int, which is undefined: on ARM it became the first level, 0 here), and
    # a value is looked up in the level it was counted in (with 2 levels, 0.6 becomes 1; 4.1.1 gave 0)
    "CImgExpression equalize() NaN|net.sf.cimg.CImgExpression|filter|float|mean=1,1,1,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=E=equalize([0/0,0.6],2,0,1);isnan(E[0])"
    "CImgExpression equalize() level|net.sf.cimg.CImgExpression|filter|float|mean=1,1,1,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=E=equalize([0.6,0.6],2,0,1);E[0]"

    # The time domain in the general context, where Source is optional (Natron#3010): the connected Source's frame
    # range (hostDemo gives every connected input the frames 0-25), else the host's default; the Mask never counts
    "ExpressionCImg range, Source|net.sf.cimg.CImgExpression|general|float|timedomain=0,25||-i Source=ramp -i Mask=none --frames 0"
    "ExpressionCImg range, Mask only|net.sf.cimg.CImgExpression|general|float|timedomain=default||-i Source=none -i Mask=ramp --frames 0"
    "ExpressionCImg range, no input|net.sf.cimg.CImgExpression|general|float|timedomain=default||-i Source=none -i Mask=none --frames 0"
    # merge() in a parallel evaluation ('*' prefix), written into pixel (0,0) of the red channel.
    # The evaluation runs in 64 chunks, whether or not the CImg bundle uses OpenMP, and whatever
    # the number of threads (CImg/patches/cimg-merge-ordered.sh, NatronGitHub/openfx-gmic#409,
    # NatronGitHub/openfx-gmic#425). S's start value counts once per chunk: S is 64, and the red
    # mean is 0.25 + 63.75/(720*576).
    "CImgExpression merge() in 64 chunks|net.sf.cimg.CImgExpression|filter|float|mean=0.250154,0.5,0.75,1+tol=0.000001||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=*begin(S=1);end(merge(S,+);i(0,0,0,0)=S);i"
    # The chunks merge in a fixed order: '=' keeps the value of the last chunk. Each chunk keeps in
    # F the offset of its first value, x+w*(y+h*c); the last chunk starts at 63/64 of the
    # 720*576*4 values, at 1632960, and the red mean is 0.25 + 1632959.75/(720*576).
    "CImgExpression merge() chunk order|net.sf.cimg.CImgExpression|filter|float|mean=4.187499,0.5,0.75,1+tol=0.000001||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=*begin(F=-1);if(F<0,F=x+w*(y+h*c));end(merge(F,=);i(0,0,0,0)=F);i"
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version: a mask of 1.5 renders as a
    # mask of 1, a mask of -0.5 as the source; the obsolete version 2 extrapolates the effect
    "CImgExpression mask 1|net.sf.cimg.CImgExpression|filter|float|tol=1e-5+mean=0.75,0.5,0.25,0+max=0.75,0.5,0.25,0||-i Mask=solid:1,1,1,1 -i Source=solid:0.25,0.5,0.75,1 expression=1-i"
    "CImgExpression mask 1.5|net.sf.cimg.CImgExpression|filter|float|tol=1e-5+mean=0.75,0.5,0.25,0+max=0.75,0.5,0.25,0||-i Mask=solid:1.5,1.5,1.5,1.5 -i Source=solid:0.25,0.5,0.75,1 expression=1-i"
    "CImgExpression mask -0.5|net.sf.cimg.CImgExpression|filter|float|tol=1e-5+mean=0.25,0.5,0.75,1+max=0.25,0.5,0.75,1||-i Mask=solid:-0.5,-0.5,-0.5,-0.5 -i Source=solid:0.25,0.5,0.75,1 expression=1-i"
    "CImgExpression 2 mask 1.5|net.sf.cimg.CImgExpression|filter|float|tol=1e-5+mean=1,0.5,0,-0.5+max=1,0.5,0,-0.5||-m 2 -i Mask=solid:1.5,1.5,1.5,1.5 -i Source=solid:0.25,0.5,0.75,1 expression=1-i"
)
