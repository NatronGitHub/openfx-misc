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

# Functional: Shader Language, WebGL 1 (the default) and WebGL 2 (GLSL ES 3.00). The shaders that check themselves are
# green, or red at a hundredth of the number of the first check that fails
_green="mean=0,1,0,1+tol=1e-6"
_webgl2="shaderLanguage=1 -s imageShaderCompile"
# - what GLSL ES 3.00 adds, with the image of each depth; the comment "// Language: WebGL 2" of the file sets the language
_stoy "WebGL 2 language" webgl2.glsl "*" "$_green+value:shaderLanguage=1" "" "mipmap0=2 -i iChannel0=checker:8 $_none --frames 0"
# - the uniforms
_uniforms="mouseParams=1 mousePosition=100,200 mouseClick=20,40 mousePressed=1 startDate=2026,11,31,1000 -i iChannel0=ramp $_none --scale 0.5 --frames 50"
_stoy "WebGL 1 uniforms" uniforms.glsl float "$_green" "" "$_uniforms"
_stoy "WebGL 2 uniforms" uniforms.glsl float "$_green" "" "$_webgl2 $_uniforms"
# - the parameters that Auto. Params makes from the uniforms and the comments
_stoy "WebGL 2 parameters" params.glsl float "mean=0.25,0.5,0.75,1+value:paramCount=6+value:paramMaxFloat0=2+value:paramMinInt1=1+value:paramMaxInt1=7+value:paramDefaultVec34=0.25,0.25,0.5+value:inputEnable1=0+value:bbox=4+value:mipmap0=0+value:wrap0=1" "" "-s autoParams -i iChannel0=solid:1,1,1,1 $_none --frames 0"
# - the channels of WebGL 1, above, in WebGL 2
_stoy "WebGL 2 iFrame" iframe.glsl float "mean=0.5,0.25,0.125,1" "" "$_webgl2 -i iChannel0=none $_none --frames 5"
_stoy "WebGL 2 unconnected channels" unconnected.glsl float "mean=0.5,0,0,1" "" "$_webgl2 -i iChannel0=solid:0.5,0.5,0.5,1 $_none --frames 0"
_stoy "WebGL 2 Alpha images" alpha.glsl "*" "mean=0.4+comps=Alpha" "" "$_webgl2 -i iChannel0=solid:0.8,0.8,0.8,0.8#alpha $_none --frames 0"
# - a tile is the same region of the full image
_stoy "WebGL 2 tile" webgl2.glsl float "$_green+tile" "" "mipmap0=2 -i iChannel0=checker:8 $_none --frames 0 --window 16,8,48,40"
# - the bounding box of iChannel0, which is not at the origin
_stoy "WebGL 2 bounding box" iframe.glsl float "mean=0.1,0.05,0.025,1+bounds=8,8,40,32" "" "$_webgl2 bbox=4 -i iChannel0=rod:8,8,40,32 $_none --scale 1 --par=1 --frames 1"
# - a preset is in WebGL 1, whatever the language was; the default source is valid in both, with the same image
for _gpu in "OpenGL opengl" "CPU cpu"; do
    tests+=("Shadertoy ${_gpu% *} preset sets WebGL 1|net.sf.openfx.Shadertoy|general|float|value:shaderLanguage=0||--gpu=${_gpu#* } shaderLanguage=1 imageShaderPreset=1 --frames 0 --scale 0.1"
            "Shadertoy ${_gpu% *} WebGL 2 default source|net.sf.openfx.Shadertoy|general|*|mean=0.511,0.505,0.5,1+framesdiffer||--gpu=${_gpu#* } shaderLanguage=1 -i iChannel0=ramp")
done
# - the messages: what needs the other language, and the line of an error (with an extra parameter: in an OSMesa
#   Shadertoy, the cleanup after the error took the parameter's value for an OpenGL object, and crashed)
_param="paramCount=1 paramType0=3 paramName0=amount"
_stoy "WebGL 2 shader in WebGL 1" texelfetch.glsl float "" "error:a WebGL 2 function~texelFetch needs Shader Language WebGL 2" "-i iChannel0=ramp $_none --frames 0"
_stoy "WebGL 1 shader in WebGL 2" iglobaltime.glsl float "" "error:a WebGL 1 uniform~iGlobalTime needs Shader Language WebGL 1" "$_webgl2 -i iChannel0=ramp $_none --frames 0"
_stoy "WebGL 1 error line" error.glsl float "" "error:line 7~0[:(]7[:()].*undeclaredVariable" "$_param -i iChannel0=ramp $_none --frames 0"
_stoy "WebGL 2 error line" error.glsl float "" "error:line 7~0[:(]7[:()].*undeclaredVariable" "$_webgl2 $_param -i iChannel0=ramp $_none --frames 0"

# Functional: the tabs Common and Buffer A to D, in files with "// Tab:" lines, which also set what the channels read
# - the order, the size, the format and the alpha of the buffers, the inputs of the node, a buffer that nothing reads
_buffers="-i iChannel0=ramp -i iChannel1=solid:0.5,0.5,0.5,0.5 -i iChannel2=solid:0.25,0.5,0.75,1 -i iChannel3=none"
_stoy "buffers" buffers.glsl "*" "$_green+value:shaderLanguage=1+value:inputSource0=5+value:inputSource1=1+value:inputSource2=4+value:mipmap0=0+value:mipmap2=1+value:wrap2=1+value:bufferBInput0=4+value:bufferBFilter0=0+value:bufferBInput1=2" "" "$_buffers --frames 0"
_stoy "buffers, WebGL 1" buffers-webgl1.glsl float "$_green" "" "-i iChannel0=none $_none --frames 3"
# - a tile: the buffers are rendered whole
_stoy "buffers, tile" buffers.glsl float "$_green+tile" "" "$_buffers --frames 0 --window 16,8,48,40"
# - each buffer from the one before, with pixels that the shader discards, a macro that makes the name of the channel, and
#   an image whose corner is not at the origin; the whole image, then a tile
_chain="bbox=4 -i iChannel0=rod:8,8,40,32 $_none --scale 1 --par=1 --frames 0"
_stoy "buffers, chain" buffers-chain.glsl float "$_green+bounds=8,8,40,32" "" "$_chain"
_stoy "buffers, chain, tile" buffers-chain.glsl float "$_green+tile" "" "$_chain --window 12,16,20,24"
# - the parameters and the inputs that Auto. Params finds in all the tabs
_stoy "buffers, parameters" buffers-params.glsl float "mean=0.25,0.5,0.75,1+value:paramCount=3+value:paramMaxFloat0=2+value:paramDefaultFloat0=0.25+value:paramDefaultFloat1=0.5+value:paramDefaultFloat2=0.75+value:inputEnable0=0+value:inputEnable1=1+value:inputEnable2=0+value:inputEnable3=1+value:bufferBInput2=1+value:bufferBFilter2=2+value:bufferBWrap2=2" "" "-s autoParams -i iChannel0=none -i iChannel1=solid:1,1,1,1 -i iChannel2=none -i iChannel3=solid:1,1,1,1 --frames 0"
# - a file without tabs is the Image tab, and empties the others: the Buffer A that it names is the label of the input
_stoy "buffers, then one tab" buffers.glsl float "mean=0.493,0.493,0.493,0.493+value:inputSource0=0+value:bufferBInput0=0" "" "imageShaderFileName=$_stoy_dir/one-tab.glsl -s imageShaderCompile $_buffers --frames 0"
# - feedback: a buffer adds 1 to the previous image of itself, or of the next buffer, from Start Frame; before it, the
#   output is transparent black, and a frame that is too far from it is an error
_stoy "buffers, feedback" buffers-self.glsl float "mean=5,5,5,5" "" "-i iChannel0=none $_none --frames 4"
_stoy "buffers, feedback, two buffers" buffers-feedback.glsl float "mean=3,3,3,3" "" "startFrame=2 -i iChannel0=none $_none --frames 4"
_stoy "buffers, feedback, tile" buffers-self.glsl float "mean=5,5,5,5+tile" "" "-i iChannel0=none $_none --frames 4 --window 16,8,48,40"
_stoy "buffers, feedback, before Start Frame" buffers-self.glsl float "mean=0,0,0,0" "" "startFrame=5 -i iChannel0=none $_none --frames 4"
_stoy "buffers, feedback, Max Replay" buffers-self.glsl float "" "error:the two params~Frame 4 needs the 4 frames before it, from Start Frame .0., and Max Replay is 3" "maxReplay=3 -i iChannel0=none $_none --frames 4"
# - the messages: the tab and the line of an error, in a buffer and in Common, an unknown tab
_stoy "buffers, error line" buffers-error.glsl float "" "error:Buffer C, line 4~Buffer C, line 4[^0-9].*undeclaredVariable" "-i iChannel0=none $_none --frames 0"
_stoy "buffers, error line in Common" buffers-common-error.glsl float "" "error:Common, line 4~Common, line 4[^0-9].*undeclaredVariable" "-i iChannel0=none $_none --frames 0"
_stoy "unknown tab" unknown-tab.glsl float "" "error:an unknown tab~the tab .Cube A. is not supported" "-i iChannel0=ramp $_none --frames 0"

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
unset _i _name _none _stoy_dir _gpu _green _webgl2 _uniforms _param _buffers _chain
unset -f _stoy
