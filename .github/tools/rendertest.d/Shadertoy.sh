# shellcheck shell=bash
# The renders of Shadertoy, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # OpenGL renders (hostDemo --gpu=opengl; skipped if hostDemo has no OpenGL context here): every
    # render must be done with OpenGL. Shadertoy's default shader mixes iChannel0 with a sine
    # pattern whose blue follows iTime; TestOpenGL draws its red rectangle over the scaled Source.
    "Shadertoy OpenGL|net.sf.openfx.Shadertoy|general|*|mean=0.511,0.505,0.5,1+framesdiffer||--gpu=opengl -i iChannel0=ramp"

    # Functional (openfx #387): the same with an RGB input, which hostDemo --gpu=opengl gives as an
    # RGB texture: the same RGB, and an opaque alpha
    # https://github.com/NatronGitHub/openfx/pull/387
    "Shadertoy OpenGL RGB input|net.sf.openfx.Shadertoy|general|*|mean=0.511,0.505,0.5,1||--gpu=opengl -i iChannel0=ramp#rgb"

    # Functional (Natron#3010): the iChannels are all optional, so the time domain is the union of
    # the connected ones (hostDemo gives each the frames 0-25), and the host's default without one
    # https://github.com/NatronGitHub/Natron/issues/3010
    "Shadertoy OpenGL range, iChannel1|net.sf.openfx.Shadertoy|general|float|timedomain=0,25||--gpu=opengl -i iChannel0=none -i iChannel1=ramp -i iChannel2=none -i iChannel3=none --frames 0"
    "Shadertoy OpenGL range, no input|net.sf.openfx.Shadertoy|general|float|timedomain=default||--gpu=opengl -i iChannel0=none -i iChannel1=none -i iChannel2=none -i iChannel3=none --frames 0"
)

# The renders below run with OpenGL, and on the CPU with the OSMesa Shadertoy (--gpu=cpu, skipped
# with the usual Shadertoy), with the same expected values.
# _stoy LABEL FILE DEPTHS EXPECTED KNOWN_BUG ARGS: the shader shadertoy/FILE, loaded from the file
# and compiled
_stoy_dir=$tools/rendertest.d/shadertoy
[ "$windows" = 0 ] || _stoy_dir=$(cygpath -m "$_stoy_dir")
_stoy() {
    local _gpu _label
    for _gpu in opengl cpu; do
        _label=OpenGL
        [ "$_gpu" = opengl ] || _label=CPU
        tests+=("Shadertoy $_label $1|net.sf.openfx.Shadertoy|general|$3|$4|$5|--gpu=$_gpu --scale 0.1 imageShaderFileName=$_stoy_dir/$2 -s imageShaderCompile $6")
    done
}
_none="-i iChannel1=none -i iChannel2=none -i iChannel3=none"

# Regression: iFrame is the frame number (it was always 0)
_stoy "iFrame" iframe.glsl float "mean=0.5,0.25,0.125,1" "" "-i iChannel0=none $_none --frames 5"

# Regression: a channel without an input is black and opaque (it was iChannel0)
_stoy "unconnected channels" unconnected.glsl float "mean=0.5,0,0,1" "" "-i iChannel0=solid:0.5,0.5,0.5,1 $_none --frames 0"

# Regression: Alpha images (on the CPU, they failed): the alpha of the output is the shader's, and a channel is black
# with the alpha of its input. At every depth
_stoy "Alpha images" alpha.glsl "*" "mean=0.4+comps=Alpha" "" "-i iChannel0=solid:0.8,0.8,0.8,0.8#alpha $_none --frames 0"

# Every Shadertoy preset (the "Load from Preset" choice, lib.sh's shadertoy_presets) compiles and
# renders, with OpenGL, without NaN (hostDemo fails a float output with NaN): MergeOut and Color
# Grid did not compile, Glitch A and B rendered NaN. A quarter-scale float frame 0 each, with a ramp
# and a checkerboard as the first two inputs. (.github/tools/render-shadertoy-osmesa.sh does the
# same on the CPU, for the OSMesa Shadertoy.)
if [ -n "$shadertoy_bundle" ]; then
    while IFS='|' read -r _i _name; do
        tests+=("Shadertoy OpenGL preset $_name|net.sf.openfx.Shadertoy|general|float|maxsec=120||--gpu=opengl -i iChannel0=ramp -i iChannel1=checker:8 imageShaderPreset=$_i --frames 0 --scale 0.25")
    done < <(shadertoy_presets "$shadertoy_bundle")
fi
unset _i _name _none _stoy_dir
unset -f _stoy
