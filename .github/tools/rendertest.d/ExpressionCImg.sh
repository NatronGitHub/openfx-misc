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
    "CImgExpression X Y scale 0.5|net.sf.cimg.CImgExpression|filter|float|mean=0.499306,0.499132,0.499306,0.499132+tol=0.0001||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=if(c%2,Y/576,X/720) --scale 0.5"
    "CImgExpression X Y|net.sf.cimg.CImgExpression|filter|float|mean=0.499306,0.499132,0.499306,0.499132+tol=0.0001||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=if(c%2,Y/576,X/720)"
    "CImgExpression X Y offset, padded|net.sf.cimg.CImgExpression|filter|float|mean=0.3595,0.2875,0.3595,0.2875+tol=0.0001||-i Source=file:autocrop.pfm@100,50 -i Mask=none expression=if(c%2,Y/1000,X/1000)"
    "CImgExpression vector X|net.sf.cimg.CImgExpression|filter|float|mean=0.5,0.5,0.5,0.5||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=X=[0.5,0.25];X[0]"
    "CImgExpression * prefix|net.sf.cimg.CImgExpression|filter|float|mean=0.5,0.5,0.5,0.5||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=*0.5"
    "CImgExpression assign in + operand|net.sf.cimg.CImgExpression|filter|float|mean=719,719,719,719||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=z=1+(y=x*2);y"
    "CImgExpression assign in - operand|net.sf.cimg.CImgExpression|filter|float|mean=0.5,1,1.5,2||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=z=1-(y=i*2);y"
    "CImgExpression assign in * operand|net.sf.cimg.CImgExpression|filter|float|mean=0.125,0.25,0.375,0.5||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=z=2*(y=i/2);y"
    "CImgExpression assign in / operand|net.sf.cimg.CImgExpression|filter|float|mean=0.125,0.25,0.375,0.5||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=z=(y=i/2)/3;y"
    "CImgExpression (V)= aliasing|net.sf.cimg.CImgExpression|filter|float|mean=0.5,0.25,1,0.75||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=A=[1,2,3,4];B=[0,1,1,0];(A)=mul(A,B,2);A[c]/4"
    "CImgExpression (V)= in place|net.sf.cimg.CImgExpression|filter|float|mean=0.75,0.75,0.75,0.75||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=A=[3,1,2];B=sort(A);(A)=B;size(B)/4"
    "CImgExpression same() result slot|net.sf.cimg.CImgExpression|filter|float|mean=1.841471,1.841471,1.841471,1.841471+tol=0.0001||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=a=1;sin(a)+same(vector38(a),vector38(a))"
    "CImgExpression string \\x without hex digits|net.sf.cimg.CImgExpression|filter|float|mean=0.470588,0.470588,0.470588,0.470588+tol=0.0001||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=s='\\xG';s[0]/255"
    "CImgExpression equalize() NaN|net.sf.cimg.CImgExpression|filter|float|mean=1,1,1,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=E=equalize([0/0,0.6],2,0,1);isnan(E[0])"
    "CImgExpression equalize() level|net.sf.cimg.CImgExpression|filter|float|mean=1,1,1,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=E=equalize([0.6,0.6],2,0,1);E[0]"

    # The time domain in the general context, where Source is optional (Natron#3010): the connected Source's frame
    # range (hostDemo gives every connected input the frames 0-25), else the host's default; the Mask never counts
    "ExpressionCImg range, Source|net.sf.cimg.CImgExpression|general|float|timedomain=0,25||-i Source=ramp -i Mask=none --frames 0"
    "ExpressionCImg range, Mask only|net.sf.cimg.CImgExpression|general|float|timedomain=default||-i Source=none -i Mask=ramp --frames 0"
    "ExpressionCImg range, no input|net.sf.cimg.CImgExpression|general|float|timedomain=default||-i Source=none -i Mask=none --frames 0"
)

# merge() in a parallel evaluation ('*' prefix), with a start value of 1 for S, written into pixel
# (0,0) of the red channel. In a CImg bundle built with OpenMP, the evaluation runs in 64 chunks
# whatever the number of threads (CImg/patches/cimg-merge-ordered.sh,
# NatronGitHub/openfx-gmic#409), and S's start value counts once per chunk: S is 64 (before, the
# number of threads), and the red mean is 0.25 + 63.75/(720*576). A bundle built without OpenMP
# evaluates the expression once, on one thread: S is 1, and the red mean 0.25 + 0.75/(720*576)
# (NatronGitHub/openfx-gmic#425).
# The bundle uses OpenMP if it links an OpenMP runtime (libgomp, libomp, Intel's libiomp5, MSVC's
# vcomp*.dll).
_cimg_openmp=0
# shellcheck disable=SC2154  # bundles and top: set by rendertest.sh
while IFS= read -r _b; do
    case "$_b" in */CImg.ofx.bundle) ;; *) continue ;; esac
    case "$_b" in /*) ;; *) _b=$top/${_b#./} ;; esac
    for _bin in "$_b"/Contents/*/CImg.ofx; do
        if [ -f "$_bin" ] && LC_ALL=C grep -a -q -i -E 'lib(g|i)?omp|vcomp[0-9]' "$_bin"; then
            _cimg_openmp=1
        fi
    done
done <<< "$bundles"
if [ $_cimg_openmp = 1 ]; then
    tests+=("CImgExpression merge() in chunks (OpenMP)|net.sf.cimg.CImgExpression|filter|float|mean=0.250154,0.5,0.75,1+tol=0.000001||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=*begin(S=1);end(merge(S,+);i(0,0,0,0)=S);i")
else
    tests+=("CImgExpression merge() one pass (no OpenMP)|net.sf.cimg.CImgExpression|filter|float|mean=0.250002,0.5,0.75,1+tol=0.000001||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=*begin(S=1);end(merge(S,+);i(0,0,0,0)=S);i")
fi
unset _b _bin _cimg_openmp
