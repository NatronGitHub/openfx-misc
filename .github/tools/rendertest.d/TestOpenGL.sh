# shellcheck shell=bash
# The renders of TestOpenGL, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # OpenGL renders (hostDemo --gpu=opengl; skipped if hostDemo has no OpenGL context here): every
    # render must be done with OpenGL. Shadertoy's default shader mixes iChannel0 with a sine
    # pattern whose blue follows iTime; TestOpenGL draws its red rectangle over the scaled Source.
    "TestOpenGL OpenGL|net.sf.openfx.TestOpenGL|filter|*|mean=0.489,0.443,0.443,0.537+changed:Source||--gpu=opengl -i Source=ramp"

    # Functional (openfx #387): the same with an RGB input, which hostDemo --gpu=opengl gives as an
    # RGB texture: the same RGB, and an opaque alpha
    # https://github.com/NatronGitHub/openfx/pull/387
    "TestOpenGL OpenGL RGB input|net.sf.openfx.TestOpenGL|filter|*|mean=0.489,0.443,0.443,1||--gpu=opengl -i Source=ramp#rgb"
)
