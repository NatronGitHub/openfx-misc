/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of openfx-misc <https://github.com/NatronGitHub/openfx-misc>,
 * (C) 2018-2021 The Natron Developers
 * (C) 2013-2018 INRIA
 *
 * openfx-misc is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * openfx-misc is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with openfx-misc.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
 * ***** END LICENSE BLOCK ***** */

/*
 * OFX Shadertoy plugin.
 *
 * References:
 * https://www.shadertoy.com (v0.8.8 for WebGL 1, v0.9.1 and later for WebGL 2, https://www.shadertoy.com/about)
 * http://www.iquilezles.org/apps/shadertoy/index2.html (original Shader Toy v0.4)
 * https://shadertoyunofficial.wordpress.com/2016/07/22/compatibility-issues-in-shadertoy-webglsl/#webgl2
 *
 */

/*
 TODO:
 - add GLSL Sandbox uniforms (except backbuffer), see doc for GLSL Sandbox uniforms at https://github.com/jolivain/glslsandbox-player/blob/master/README#L112
 */

#if defined(OFX_SUPPORTS_OPENGLRENDER) || defined(HAVE_OSMESA) // at least one is required for this plugin

#include "Shadertoy.h"

#include <cfloat> // DBL_MAX
#include <cstddef>
#include <climits>
#include <cstring>
#include <cstdio>
#include <cmath>
#include <string>
#include <set>
#include <vector>
#include <fstream>
#include <streambuf>
#ifdef DEBUG
#include <iostream>
#endif

#if defined(_WIN32) || defined(__WIN32__) || defined(WIN32)
#include <windows.h>
#endif

#include "ofxsImageEffect.h"
#include "ofxsMacros.h"
#include "ofxOpenGLRender.h"
#include "ofxsCoords.h"
#include "ofxsFormatResolution.h"
#include "ofxsTime.h"
#include "ofxsOGLRender.h"

using namespace OFX;

using std::string;

namespace Shadertoy {

//OFXS_NAMESPACE_ANONYMOUS_ENTER // defines external classes
#define NBINPUTS SHADERTOY_NBINPUTS
#define NBUNIFORMS SHADERTOY_NBUNIFORMS
#define NBBUFFERS SHADERTOY_NBBUFFERS
#define NBTABS SHADERTOY_NBTABS

#define kPluginName "Shadertoy"
#define kPluginGrouping "Filter"
#define kPluginDescription \
    "Apply a Shadertoy fragment shader. See http://www.shadertoy.com\n" \
    "\n" \
    "This plugin runs the image shaders of Shadertoy https://www.shadertoy.com. It also renders their buffers (see \"Common and Buffer tabs\" below). Sound is not supported.\n" \
    "\n" \
    "The \"Shader Language\" parameter, in the \"Image Shader\" group, gives the language of the shader source:\n" \
    "\n" \
    "* WebGL 2: the language of the shaders of shadertoy.com since Shadertoy 0.9.1, GLSL ES 3.0 https://www.khronos.org/registry/OpenGL/specs/es/3.0/GLSL_ES_Specification_3.00.pdf. It is compiled as GLSL 3.30, and needs OpenGL 3.3 or later for a GPU render (always available on macOS).\n" \
    "* WebGL 1 (the default): the language of the shaders of shadertoy.com until Shadertoy 0.8.8, GLSL ES 1.0 https://www.khronos.org/registry/OpenGL/specs/es/2.0/GLSL_ES_Specification_1.00.pdf, and of the presets. It is compiled as GLSL 1.20.\n" \
    "\n" \
    "This help only covers the parts of GLSL ES that are relevant for Shadertoy. For the complete specification please have a look at the GLSL ES 3.0 https://www.khronos.org/registry/OpenGL/specs/es/3.0/GLSL_ES_Specification_3.00.pdf and GLSL ES 1.0 https://www.khronos.org/registry/OpenGL/specs/es/2.0/GLSL_ES_Specification_1.00.pdf specifications, or at the OpenGL ES 3.0 https://www.khronos.org/files/opengles3-quick-reference-card.pdf and OpenGL ES 2.0 https://www.khronos.org/files/opengles20-reference-card.pdf quick reference cards.\n" \
    "See also the Shadertoy/GLSL tutorial https://www.shadertoy.com/view/Md23DV.\n" \
    "\n" \
    "Running a shader of shadertoy.com\n" \
    "\n" \
    "1. In the \"Image Shader\" group, copy the code of the \"Image\" tab of the shader into \"Source\". If the shader has other tabs, copy the code of each one into the source of the group that has its name, \"Common\" or \"Buffer A\" to \"Buffer D\", and set the \"Input\" of each channel of each tab (see \"Common and Buffer tabs\" below).\n" \
    "2. Set \"Shader Language\" to \"WebGL 2\", then press \"Compile\". If there is an error, the line numbers in its messages are those of \"Source\", or of the tab that the message names.\n" \
    "3. Connect an image to each iChannel input that the shader uses, and set the filter and wrap parameters of that input as on the web site.\n" \
    "\n" \
    "A comment line `// Language: WebGL 2` (or `// Language: WebGL 1`) in the source sets \"Shader Language\" when the source is loaded from a file or a preset, pasted, or edited. Without this comment, \"Shader Language\" stays as it is, except when a preset is loaded: a preset without this comment is in WebGL 1. Undoing a paste brings back the source, but not \"Shader Language\".\n" \
    "\n" \
    "The differences with the web site are:\n" \
    "\n" \
    "* Alpha: the alpha channel that the shader writes is kept in the output, where the web site shows an opaque image. Some shaders leave alpha to 0, and their image then disappears when it is merged over another one: add `fragColor.a = 1.;` at the end of `mainImage()`.\n" \
    "* Inputs: the channels are 2D images. Cubemaps, volumes, the keyboard, the microphone and the VR function `mainVR()` are not supported. As on the web site, a channel without an input is black and opaque.\n" \
    "* Time: `iTime` and `iFrame` follow the timeline, where the web site counts from the start of the playback. With feedback, they count from Start Frame (see below). `iTimeDelta` is always the duration of one frame.\n" \
    "* Mouse: while \"Mouse Pressed\" is on, `iMouse.w` is positive at every frame, where on the web site it is positive only at the frame of the click.\n" \
    "* Date: `iDate` is computed from \"Start Date\" and the timeline, not from the clock.\n" \
    "* Sound: `iSampleRate` is always 44100.\n" \
    "* Other names: `iCh0` to `iCh3` and `st_assert()` do not exist.\n" \
    "* Variables: on the web site, the variables that the shader does not initialize are usually set to 0. Here their value depends on the graphics driver: initialize them.\n" \
    "* Gamma correction: see \"Issues with Gamma correction\" below.\n" \
    "\n" \
    "Image shaders\n" \
    "\n" \
    "Image shaders implement the `mainImage()` function in order to generate the procedural images by computing a color for each pixel. This function is expected to be called once per pixel, and it is responsibility of the host application to provide the right inputs to it and get the output color from it and assign it to the screen pixel. The prototype is:\n" \
    "\n" \
    "`void mainImage( out vec4 fragColor, in vec2 fragCoord );`\n" \
    "\n" \
    "where `fragCoord` contains the pixel coordinates for which the shader needs to compute a color. The coordinates are in pixel units, ranging from 0.5 to resolution-0.5, over the rendering surface, where the resolution is passed to the shader through the `iResolution` uniform (see below).\n" \
    "\n" \
    "The resulting color is gathered in `fragColor` as a four component vector.\n" \
    "\n" \
    "Language:\n" \
    "\n" \
    "    Preprocessor: # #define #undef #if #ifdef #ifndef #else #elif #endif #error #pragma #extension #version #line\n" \
/*"    Operators: () + - ! * / % < > <= >= == != && ||\n"*/ \
    "    Operators: usual GLSL/C/C++/Java operators\n" \
    "    Comments: // /* */\n" \
    "    Types: void bool int float vec2 vec3 vec4 bvec2 bvec3 bvec4 ivec2 ivec3 ivec4 mat2 mat3 mat4 sampler2D\n" \
    "    Function Parameter Qualifiers: [none], in, out, inout\n" \
    "    Global Variable Qualifiers: const\n" \
    "    Vector Components: .xyzw .rgba .stpq\n" \
    "    Flow Control: if else for return break continue\n" \
    "    Output: vec4 fragColor\n" \
    "    Input: vec2 fragCoord\n" \
    "    WebGL 2 only: uint uvec2 uvec3 uvec4, mat2x3 and the other non-square matrices, integer operators (remainder, shifts, and bitwise and, or, exclusive or, not), switch, arrays with initial values (float a[3] = float[3](1., 2., 3.);) and a .length(), integer constants such as 0xffu\n" \
    "\n" \
    "\n" \
    "Built-in Functions (see http://www.shaderific.com/glsl-functions/ for details):\n" \
    "\n" \
    "Angle and Trigonometry Functions\n" \
    "    type radians (type degrees)\n" \
    "    type degrees (type radians)\n" \
    "    type sin (type angle)\n" \
    "    type cos (type angle)\n" \
    "    type tan (type angle)\n" \
    "    type asin (type x)\n" \
    "    type acos (type x)\n" \
    "    type atan (type y, type x)\n" \
    "    type atan (type y_over_x)\n" \
    "\n" \
    "Exponential Functions\n" \
    "    type pow (type x, type y)\n" \
    "    type exp (type x)\n" \
    "    type log (type x)\n" \
    "    type exp2 (type x)\n" \
    "    type log2 (type x)\n" \
    "    type sqrt (type x)\n" \
    "    type inversesqrt (type x)\n" \
    "\n" \
    "Common Functions\n" \
    "    type abs (type x)\n" \
    "    type sign (type x)\n" \
    "    type floor (type x)\n" \
    "    type ceil (type x)\n" \
    "    type fract (type x)\n" \
    "    type mod (type x, float y)\n" \
    "    type mod (type x, type y)\n" \
    "    type min (type x, type y)\n" \
    "    type min (type x, float y)\n" \
    "    type max (type x, type y)\n" \
    "    type max (type x, float y)\n" \
    "    type clamp (type x, type minV, type maxV)\n" \
    "    type clamp (type x, float minV, float maxV)\n" \
    "    type mix (type x, type y, type a)\n" \
    "    type mix (type x, type y, float a)\n" \
    "    type step (type edge, type x)\n" \
    "    type step (float edge, type x)\n" \
    "    type smoothstep (type a, type b, type x)\n" \
    "    type smoothstep (float a, float b, type x)\n" \
    "\n" \
    "Geometric Functions\n" \
    "    float length (type x)\n" \
    "    float distance (type p0, type p1)\n" \
    "    float dot (type x, type y)\n" \
    "    vec3 cross (vec3 x, vec3 y)\n" \
    "    type normalize (type x)\n" \
    "    type faceforward (type N, type I, type Nref)\n" \
    "    type reflect (type I, type N)\n" \
    "    type refract (type I, type N,float eta)\n" \
    "\n" \
    "Matrix Functions\n" \
    "    mat matrixCompMult (mat x, mat y)\n" \
    "\n" \
    "Vector Relational Functions\n" \
    "    bvec lessThan(vec x, vec y)\n" \
    "    bvec lessThan(ivec x, ivec y)\n" \
    "    bvec lessThanEqual(vec x, vec y)\n" \
    "    bvec lessThanEqual(ivec x, ivec y)\n" \
    "    bvec greaterThan(vec x, vec y)\n" \
    "    bvec greaterThan(ivec x, ivec y)\n" \
    "    bvec greaterThanEqual(vec x, vec y)\n" \
    "    bvec greaterThanEqual(ivec x, ivec y)\n" \
    "    bvec equal(vec x, vec y)\n" \
    "    bvec equal(ivec x, ivec y)\n" \
    "    bvec equal(bvec x, bvec y)\n" \
    "    bvec notEqual(vec x, vec y)\n" \
    "    bvec notEqual(ivec x, ivec y)\n" \
    "    bvec notEqual(bvec x, bvec y)\n" \
    "    bool any(bvec x)\n" \
    "    bool all(bvec x)\n" \
    "    bvec not(bvec x)\n" \
    "\n" \
    "Texture Lookup Functions\n" \
    "    vec4 texture2D(sampler2D sampler, vec2 coord )\n" \
    "    vec4 texture2D(sampler2D sampler, vec2 coord, float bias)\n" \
    "    vec4 textureCube(samplerCube sampler, vec3 coord)\n" \
    "    vec4 texture2DProj(sampler2D sampler, vec3 coord )\n" \
    "    vec4 texture2DProj(sampler2D sampler, vec3 coord, float bias)\n" \
    "    vec4 texture2DProj(sampler2D sampler, vec4 coord)\n" \
    "    vec4 texture2DProj(sampler2D sampler, vec4 coord, float bias)\n" \
    "    vec4 texture2DLodEXT(sampler2D sampler, vec2 coord, float lod)\n" \
    "    vec4 texture2DProjLodEXT(sampler2D sampler, vec3 coord, float lod)\n" \
    "    vec4 texture2DProjLodEXT(sampler2D sampler, vec4 coord, float lod)\n" \
    "    vec4 textureCubeLodEXT(samplerCube sampler, vec3 coord, float lod)\n" \
    "    vec4 texture2DGradEXT(sampler2D sampler, vec2 P, vec2 dPdx, vec2 dPdy)\n" \
    "    vec4 texture2DProjGradEXT(sampler2D sampler, vec3 P, vec2 dPdx, vec2 dPdy)\n" \
    "    vec4 texture2DProjGradEXT(sampler2D sampler, vec4 P, vec2 dPdx, vec2 dPdy)\n" \
    "    vec4 textureCubeGradEXT(samplerCube sampler, vec3 P, vec3 dPdx, vec3 dPdy)\n" \
    "\n" \
    "In WebGL 2, the functions above with a name that starts with texture2D or textureCube do not exist, and the lookup functions are:\n" \
    "    vec4 texture(sampler2D sampler, vec2 coord)\n" \
    "    vec4 texture(sampler2D sampler, vec2 coord, float bias)\n" \
    "    vec4 textureLod(sampler2D sampler, vec2 coord, float lod)\n" \
    "    vec4 textureGrad(sampler2D sampler, vec2 P, vec2 dPdx, vec2 dPdy)\n" \
    "    vec4 textureProj(sampler2D sampler, vec3 coord)\n" \
    "    vec4 texelFetch(sampler2D sampler, ivec2 pixel, int lod)\n" \
    "    ivec2 textureSize(sampler2D sampler, int lod)\n" \
    "\n" \
    "WebGL 2 Functions\n" \
    "    type sinh, cosh, tanh, asinh, acosh, atanh (type x)\n" \
    "    type trunc, round, roundEven (type x)\n" \
    "    type modf (type x, out type i)\n" \
    "    mat transpose (mat m), mat inverse (mat m), float determinant (mat m), mat outerProduct (vec c, vec r)\n" \
    "    bvec isnan (type x), bvec isinf (type x)\n" \
    "    floatBitsToInt, floatBitsToUint, intBitsToFloat, uintBitsToFloat\n" \
    "    packHalf2x16, unpackHalf2x16, packUnorm2x16, unpackUnorm2x16, packSnorm2x16, unpackSnorm2x16\n" \
    "\n" \
    "Function Derivatives\n" \
    "    type dFdx( type x ), dFdy( type x )\n" \
    "    type fwidth( type p )\n" \
    "\n" \
    "\n" \
    "How-to\n" \
    "\n" \
    "    Use structs: struct myDataType { float occlusion; vec3 color; }; myDataType myData = myDataType(0.7, vec3(1.0, 2.0, 3.0));\n" \
    "    Initialize arrays: arrays cannot be initialized in WebGL 1. In WebGL 2: float a[2] = float[2](1., 2.);\n" \
    "    Do conversions: int a = 3; float b = float(a);\n" \
    "    Do component swizzling: vec4 a = vec4(1.0,2.0,3.0,4.0); vec4 b = a.zyyw;\n" \
    "    Access matrix components: mat4 m; m[1] = vec4(2.0); m[0][0] = 1.0; m[2][3] = 2.0;\n" \
    "\n" \
    "\n" \
    "Be careful!\n" \
    "\n" \
    "    the f suffix for floating pont numbers: 1.0f is illegal in GLSL. You must use 1.0\n" \
    "    saturate(): saturate(x) doesn't exist in GLSL. Use clamp(x,0.0,1.0) instead\n" \
    "    pow/sqrt: please don't feed sqrt() and pow() with negative numbers. Add an abs() or max(0.0,) to the argument\n" \
    "    mod: please don't do mod(x,0.0). This is undefined in some platforms\n" \
    "    variables: initialize your variables! Don't assume they'll be set to zero by default\n" \
    "    functions: don't call your functions the same as some of your variables\n" \
    "\n" \
    "\n" \
    "Shadertoy Inputs\n" \
    "vec3	iResolution	image	The viewport resolution (z is pixel aspect ratio, usually 1.0)\n" \
    "float	iTime	image/sound	Current time in seconds\n" \
    "float	iTimeDelta	image	Time it takes to render a frame, in seconds\n" \
    "int	iFrame	image	Current frame (the frame number on the timeline, or from Start Frame with feedback)\n" \
    "float	iFrameRate	image	Number of frames per second (WebGL 2 only)\n" \
    "float	iChannelTime[" STRINGISE(NBINPUTS) "]	image	Time for channel (if video or sound), in seconds\n" \
    "vec3	iChannelResolution[" STRINGISE(NBINPUTS) "]	image/sound	Input texture resolution for each channel\n" \
    "vec2   iChannelOffset[" STRINGISE(NBINPUTS) "]   image   Input texture offset in pixel coords for each channel\n" \
    "vec4	iMouse	image	xy = current pixel coords (if LMB is down). zw = click pixel\n" \
    "sampler2D	iChannel{i}	image/sound	Sampler for input textures i\n" \
    "vec4	iDate	image/sound	Year, month, day, time in seconds in .xyzw\n" \
    "float	iSampleRate	image/sound	The sound sample rate (typically 44100)\n" \
    "vec2	iRenderScale	image	The OpenFX render scale (e.g. 0.5,0.5 when rendering half-size) [OFX plugin only]\n" \
    "\n" \
    "Shadertoy Outputs\n" \
    "For image shaders, fragColor is used as output channel. Its alpha channel is the alpha channel of the output image: set it to 1.0 for an opaque image.\n" \
    "\n" \
    "For sound shaders, the mainSound() function returns a vec2 containing the left and right (stereo) sound channel wave data.\n" \
    "\n" \
    "OpenFX extensions to Shadertoy\n" \
    "\n" \
    "Shadertoy was extended to:\n" \
    "\n" \
    "* Expose shader parameters as uniforms, which are presented as OpenFX parameters.\n" \
    "* Provide the description and help for these parameters directly in the GLSL code.\n" \
    "* Add a default uniform containing the render scale. In OpenFX, a render scale of 1 means that the image is rendered at full resolution, 0.5 at half resolution, etc. This can be used to scale parameter values so that the final aspect does not depend on the render scale. For example, a blur size parameter given in pixels at full resolution would have to be multiplied by the render scale.\n" \
    "* Add a default uniform containing the offset of the processed texture with respect to the position of the origin.\n" \
    "\n" \
    "The extensions are:\n" \
    "\n" \
    "* The pre-defined `iRenderScale` uniform contains the current render scale. Basically all pixel sizes must be multiplied by the renderscale to get a scale-independent effect. For compatibility with Shadertoy, the first line that starts with `const vec2 iRenderScale` is ignored (the full line should be `const vec2 iRenderScale = vec2(1.,1.);`).\n" \
    "* The pre-defined `iChannelOffset` uniform contains the texture offset for each channel relative to channel 0. For compatibility with Shadertoy, the first line that starts with `const vec2 iChannelOffset` is ignored (the full line should be `const vec2 iChannelOffset[4] = vec2[4]( vec2(0.,0.), vec2(0.,0.), vec2(0.,0.), vec2(0.,0.) );`).\n" \
    "* The shader may define additional uniforms, which should have a default value, as in `uniform vec2 blurSize = vec2(5., 5.);`.\n" \
    "  These uniforms can be made available as OpenFX parameters using settings in the 'Extra parameters' group, which can be set automatically using the 'Auto. Params' button (automatic parameters are only updated if the node is connected to a Viewer).\n" \
    "  A parameter label and help string can be given in the comment on the same line. The help string must be in parenthesis.\n" \
    "  `uniform vec2 blurSize = vec2(5., 5.); // Blur Size (The blur size in pixels.)`\n" \
    "  min/max values can also be given after a comma. The strings must be exactly `min=` and `max=`, without additional spaces, separated by a comma, and the values must have the same dimension as the uniform:\n" \
    "  `uniform vec2 blurSize = vec2(5., 5.); // Blur Size (The blur size in pixels.), min=(0.,0.), max=(1000.,1000.)`\n" \
    "* The following comment line placed in the shader gives a label and help string to input 1 (the comment must be the only thing on the line):\n" \
    "  `// iChannel1: Noise (A noise texture to be used for random number calculations. The texture should not be frame-varying.)`\n" \
    "* This one also sets the filter and wrap parameters:\n" \
    "  `// iChannel0: Source (Source image.), filter=linear, wrap=clamp`\n" \
    "* The following comment line sets the \"Shader Language\" parameter when the source is loaded, pasted or edited (possible values are WebGL 1 and WebGL 2):\n" \
    "  `// Language: WebGL 2`\n" \
    "* These comment lines make a channel read a buffer, and start a tab in a file (see \"Common and Buffer tabs\" below):\n" \
    "  `// iChannel0: Buffer A, filter=nearest, wrap=clamp`\n" \
    "  `// Tab: Buffer A`\n" \
    "* And this one sets the output bounding box (possible values are Default, Union, Intersection, and iChannel0 to iChannel3):\n" \
    "  `// BBox: iChannel0`\n" \
    "\n" \
    "\n" \
    "Converting a Shadertoy for use in OpenFX\n" \
    "\n" \
    "To better understand how to modify a Shadertoy for OpenFX, let use take the simple Gaussian blur https://www.shadertoy.com/view/XdfGDH example, which is also available as a preset in the Shadertoy node.\n" \
    "\n" \
    "In Natron, create a new project, create a Shadertoy node, connect the input 1 of the Viewer to the output of the Shadertoy node. This should give you a blurry color image that corresponds to the default Shadertoy source code. The Shadertoy node should have four inputs, named \"iChannel0\" to \"iChannel3\".\n" \
    "\n" \
    "In the Shadertoy node parameters, open the \"Image Shader\" group. You should see the GLSL source code. Now in the \"Load from Preset\" choice, select \"Blur/Gaussian Blur\". The viewer should display a black image, but you should also notice that the Shadertoy node now has two visible inputs: \"Source\" and \"Modulate\" (on hosts that do not let a plug-in rename its inputs, these inputs are still called iChannel0 and iChannel1). Create a Read node that reads a still image or a video, and connect it to the \"Source\" input. A blurred version of the image should now appear in the viewer. You should also notice that two parameters appeared at the top of the parameters for the Shadertoy node: \"Size\" and \"Modulate\". Play with the \"Size\" parameter and see how it affects the blur size (you may have to zoom on the image to see precisely the effect).\n" \
    "\n" \
    "Now let us examine the modifications that were brought to the original GLSL code https://www.shadertoy.com/view/XdfGDH:\n" \
    "\n" \
    "These three comment lines describe the label, filter, and wrap parameters for each input, as well as the size of the output bounding box (also called \"region of definition\"):\n" \
    "\n" \
    "    // iChannel0: Source, filter=linear, wrap=clamp\n" \
    "    // iChannel1: Modulate (Image containing a factor to be applied to the Blur size in the first channel), filter=linear, wrap=clamp\n" \
    "    // BBox: iChannel0\n" \
    "\n" \
    "Two constant global variables were added, which are ignored by the Shadertoy plugin, so that you can still copy-and-paste the source code in Shadertoy 0.8.8 and it still works (unfortunately, it does not work anymore with later versions of Shadertoy). You can safely ignore these:\n" \
    "\n" \
    "    const vec2 iRenderScale = vec2(1.,1.);\n" \
    "    const vec2 iChannelOffset[4] = vec2[4]( vec2(0.,0.), vec2(0.,0.), vec2(0.,0.), vec2(0.,0.) );\n" \
    "\n" \
    "Then the uniform section gives the list of what will appear as OpenFX parameters, together with their default value, label, help string, and default range. Note that in the original Shadertoy code, the blur size was a constant hidden inside the code. Finding out the parameters of a Shadertoy requires precise code inspection. If you modify this part of the code, pressing the \"Auto. Params\" button will apply these changes to the OpenFX parameters:\n" \
    "\n" \
    "uniform float size = 10.; // Size (Size of the filter kernel in pixel units. The standard deviation of the corresponding Gaussian is size/2.4.), min=0., max=21.\n" \
    "uniform bool perpixel_size = false; // Modulate (Modulate the blur size by multiplying it by the first channel of the Modulate input)\n" \
    "\n" \
    "In the `mainImage` function, which does the processing, we compute the `mSize` and `kSize` variables, which are the kernel size and mask size for that particular algorithm, from the \"Size\" parameter, multiplied by the render scale to get a scale-invariant effect. If the \"Modulate\" check box is on, we also multiply the size by the value found in the first channel (which is red, not alpha) of the \"Modulate\" input, which is in the iChannel1 texture according to the comments at the beginning of the source code. This can be use to modulate the blur size depending on the position in the image. The \"Modulate\" input may be for example connected to the output of a Roto node (with the \"R\" checkbox checked in the Roto node). Since the Roto output may not have the same size and origin as the Source image, we take care of these by using the iChannelOffset and iChannelResolution values for input 1.\n" \
    "\n" \
    "    float fSize = size * iRenderScale.x;\n" \
    "    if (perpixel_size) {\n" \
    "      fSize *= texture2D(iChannel1, (fragCoord.xy-iChannelOffset[1].xy)/iChannelResolution[1].xy).x;\n" \
    "    }\n" \
    "    int kSize = int(min(int((fSize-1)/2), KSIZE_MAX));\n" \
    "    int mSize = kSize*2+1;\n" \
    "\n" \
    "In the rest of the code, the only difference is that the blur size is not constant and equal to 7, but comes from the fSize variable:\n" \
    "\n" \
    "    float sigma = fSize / 2.4;\n" \
    "\n" \
    "\n" \
    "Issues with Gamma correction\n" \
    "\n" \
    "OpenGL processing supposes all textures are linear, i.e. not gamma-compressed. This for example about bilinear interpolation on textures: this only works if the intensities are represented linearly. So a proper OpenGL rendering pipe should in principle:\n" \
    "\n" \
    "1. Convert all textures to a linear representation (many 8-bit textures are gamma-compressed)\n" \
    "2. Render with OpenGL\n" \
    "3. Gamma-compress the linear framebuffer for display\n" \
    "\n" \
    "When processing floating-point buffers in OpenFX, the color representation is usually linear, which means that the OpenFX host usually performs steps 1 and 3 anyway (Natron does): the images given to an OpenFX plugins are in linear color space, and their output is also supposed to be linear.\n" \
    "\n" \
    "However, many OpenGL applications, including Shadertoy and most games, skip steps 1 and 3 (mainly for performance issue): they process gamma-compressed textures as if they were linear, and sometimes have to boost their output by gamma compression so that it looks nice on a standard display (which usually accepts a sRGB-compressed framebuffer).\n" \
    "\n" \
    "This is why many shaders from Shadertoy convert their output from linear to sRGB or gamma=2.2, see for example the `srgb2lin` and `lin2srgb` functions in https://www.shadertoy.com/view/XsfXzf . These conversions *must* be removed when using the shader in OpenFX.\n" \
    "\n" \
    "An alternative solution would be to convert all Shadertoy inputs from linear to sRGB, and convert back all outputs to linear, either inside the Shadertoy node, or using external conversion nodes (such as OCIOColorSpace). But this is a bad option, because this adds useless processing. Removing the srgb2lin and lin2srgb conversions from the shader source is a much better option (these functions may have different names, or there may simply be operations line `pow(c,vec3(2.2))` and/or `pow(c,vec3(1./2.2))` in the GLSL code).\n" \
    "\n" \
    "As an example, take a look at the changes made to the [Barrel Blur Chroma](https://www.shadertoy.com/view/XssGz8) Shadertoy: the OpenFX version is available as a preset in the Shadertoy node as \"Effects/Barrel Blur Chroma\". When it was converted to OpenFX, all gamma compression and decompression operations were identified and removed.\n" \
    "\n" \
    "\n" \
    "Common and Buffer tabs\n" \
    "\n" \
    "A shader of shadertoy.com may have a Common tab, whose code comes before that of all the other tabs, and four buffers, Buffer A to Buffer D. A buffer is an image that the other tabs can read. For each frame, the tabs are rendered in the order Buffer A, Buffer B, Buffer C, Buffer D, Image. A buffer that Image does not use, directly or through another buffer, is not rendered.\n" \
    "\n" \
    "In the \"Image Shader\" group:\n" \
    "\n" \
    "* Each tab has a source: \"Source\" for Image, and one in each of the groups \"Common\", \"Buffer A\", \"Buffer B\", \"Buffer C\" and \"Buffer D\". A buffer without a source does not exist, and is read as black.\n" \
    "* In each tab, the \"Input\" of iChannel0 to iChannel3 is an input of the node or a buffer. It is next to the filter and the wrap mode of this channel, and is visible if the code uses the channel. On the web site, click on a tab to see what its channels read.\n" \
    "\n" \
    "A comment line in the source of the tab can set the input, the filter and the wrap mode of a channel. It is read when a file or a preset is loaded, and by \"Reload\" and \"Auto. Params\":\n" \
    "\n" \
    "    // iChannel0: Buffer A, filter=nearest, wrap=clamp\n" \
    "    // iChannel1: iChannel2\n" \
    "\n" \
    "Here, iChannel0 reads Buffer A, and iChannel1 reads the third input of the node. A new shader, from \"Load from File\" or \"Load from Preset\", replaces everything: a channel without this comment reads the input of the node that has its number, and a buffer is read with the linear filter and the clamp wrap mode if the comment does not give them. \"Reload\" and \"Auto. Params\" change only what a comment gives, and keep what was set by hand. A comment that gives a channel another input also gives it the default filter and wrap mode of that input. If the file no longer has a buffer, \"Reload\" makes the channels that read it those of a new shader. BBox always keeps its value if no comment gives it.\n" \
    "\n" \
    "A comment in Common is for the channels of all the tabs that have no comment of their own. If the buffer that a comment names has no source, the channel reads the input of the node, and the name is the label of that input. Selecting an input of the node for a channel enables that input.\n" \
    "\n" \
    "A file, or a preset, can hold all the tabs. Each one starts with a line that names it:\n" \
    "\n" \
    "    // Tab: Common\n" \
    "    // Tab: Buffer A\n" \
    "    // Tab: Image\n" \
    "\n" \
    "The text before the first of these lines belongs to Common, with its comments on the channels. A line that starts with `// Tab:` counts even inside a comment `/* */`. Loading a file replaces all the tabs: a file without these lines is the Image tab, and the other tabs are emptied. These lines only work in a file: in a source, they are comments.\n" \
    "\n" \
    "The limits are:\n" \
    "\n" \
    "* Inputs: all the tabs share the four inputs of the node.\n" \
    "* Same image in two channels: if two channels of a tab read the same image, both have the filter and the wrap mode of the last one.\n" \
    "* Extra parameters: a uniform that has the same name in several tabs is one parameter. It must have the same type in all of them.\n" \
    "* Size: a buffer has the size of `iResolution`. It is made of 32-bit floating-point numbers that are not limited to the range 0 to 1, and its alpha channel is kept. A host that renders an image in several parts renders the buffers again for each part. A buffer takes 16 bytes per pixel, and a third more if a tab reads it with a mipmap filter. A shader with feedback keeps two images of each buffer. The CPU renderer takes more: with four buffers, a render of a 4096x2160 image took 1.1 to 1.5 GB, where the Image tab alone took 0.25 GB, and each render that a host runs in parallel takes its own.\n" \
    "\n" \
    "\n" \
    "Feedback: the image of the previous frame\n" \
    "\n" \
    "A buffer that reads itself, or a buffer after it, reads the image of the previous frame. Simulations, trails and accumulations work this way. The image of a frame then depends on all the frames before it:\n" \
    "\n" \
    "* Start Frame is the first frame of the buffers. They are black and transparent before it. iFrame and iTime count from it, and the output is black and transparent before it.\n" \
    "* Playing forward computes one frame at a time, from the buffers that were kept. A host that renders several frames at once, as Natron's viewer does, may ask for them out of order: some are then computed again, more of them with OpenGL than on the CPU, and playing is slower. When it writes files, and if no buffer reads an input, Natron renders one frame at a time, in order, so that no frame is computed twice. For a very small shader, this can take longer than several frames at once. After a jump, a step backward or a change of a parameter, and at the first frame that a render farm gives to a computer, all the frames from Start Frame are computed again. The image of a frame is the same in any order. Each frame reads the parameters, the mouse and the inputs of the node at its own time.\n" \
    "* Max Replay is the most frames that one render may compute before its own. Beyond it, the render stops with an error: set Max Replay higher, set Start Frame closer, or, if no buffer reads an input of the node, render the frames in order. A jump, or a part of a render farm's job that starts far from Start Frame, can thus give this error where playing from Start Frame does not.\n" \
    "* Reset Buffers frees the buffers that are kept, and computes them again.\n" \
    "\n" \
    "If a buffer of such a shader reads an input of the node, the buffers are kept only during the render of a sequence, since the input may have changed. In a viewer, and in a host that renders each frame as a sequence, as Natron does, every frame is computed from Start Frame again: this takes longer and longer. On a busy Mac, with an input image of 1920x1080 pixels, frame 500 took 5 to 8 seconds in Natron, and half a second without the input. Every frame that is more than Max Replay frames after Start Frame is then an error. Set Start Frame close to the frames that you need, or let only Image read the inputs.\n" \
    "\n" \
    "Two graphics cards, or the GPU and the CPU, round numbers differently. A simulation that amplifies small differences may look different on each, and at each render scale: render all its frames on the same kind of computer.\n" \
    "\n" \
    "Default textures and videos\n" \
    "\n" \
    "The default shadertoy textures and videos are available from the Shadertoy web site. In order to mimic the behavior of each shader, download the corresponding textures or videos and connect them to the proper input.\n" \
    "\n" \
    "- Textures: https://www.shadertoy.com/presets/tex00.jpg https://www.shadertoy.com/presets/tex01.jpg https://www.shadertoy.com/presets/tex02.jpg https://www.shadertoy.com/presets/tex03.jpg https://www.shadertoy.com/presets/tex04.jpg https://www.shadertoy.com/presets/tex05.jpg https://www.shadertoy.com/presets/tex06.jpg https://www.shadertoy.com/presets/tex07.jpg https://www.shadertoy.com/presets/tex08.jpg https://www.shadertoy.com/presets/tex09.jpg https://www.shadertoy.com/presets/tex10.png https://www.shadertoy.com/presets/tex11.png https://www.shadertoy.com/presets/tex12.png ttps://www.shadertoy.com/presets/tex14.png https://www.shadertoy.com/presets/tex15.png https://www.shadertoy.com/presets/tex16.png https://www.shadertoy.com/presets/tex17.jpg https://www.shadertoy.com/presets/tex18.jpg https://www.shadertoy.com/presets/tex19.png https://www.shadertoy.com/presets/tex20.jpg https://www.shadertoy.com/presets/tex21.png\n" \
    "- Videos: https://www.shadertoy.com/presets/vid00.ogv https://www.shadertoy.com/presets/vid01.webm https://www.shadertoy.com/presets/vid02.ogv https://www.shadertoy.com/presets/vid03.webm\n" \
    "- Cubemaps: https://www.shadertoy.com/presets/cube00_0.jpg https://www.shadertoy.com/presets/cube01_0.png https://www.shadertoy.com/presets/cube02_0.jpg https://www.shadertoy.com/presets/cube03_0.png https://www.shadertoy.com/presets/cube04_0.png https://www.shadertoy.com/presets/cube05_0.png" \



#define kPluginDescriptionMarkdown \
    "Apply a [Shadertoy](http://www.shadertoy.com) fragment shader.\n" \
    "\n" \
    "This plugin runs the image shaders of [Shadertoy](https://www.shadertoy.com). It also renders their buffers (see \"Common and Buffer tabs\" below). Sound is not supported.\n" \
    "\n" \
    "The \"Shader Language\" parameter, in the \"Image Shader\" group, gives the language of the shader source:\n" \
    "\n" \
    "* __WebGL 2__: the language of the shaders of shadertoy.com since Shadertoy 0.9.1, [GLSL ES 3.0](https://www.khronos.org/registry/OpenGL/specs/es/3.0/GLSL_ES_Specification_3.00.pdf). It is compiled as GLSL 3.30, and needs OpenGL 3.3 or later for a GPU render (always available on macOS).\n" \
    "* __WebGL 1__ (the default): the language of the shaders of shadertoy.com until Shadertoy 0.8.8, [GLSL ES 1.0](https://www.khronos.org/registry/OpenGL/specs/es/2.0/GLSL_ES_Specification_1.00.pdf), and of the presets. It is compiled as GLSL 1.20.\n" \
    "\n" \
    "This help only covers the parts of GLSL ES that are relevant for Shadertoy. For the complete specification please have a look at the [GLSL ES 3.0](https://www.khronos.org/registry/OpenGL/specs/es/3.0/GLSL_ES_Specification_3.00.pdf) and [GLSL ES 1.0](https://www.khronos.org/registry/OpenGL/specs/es/2.0/GLSL_ES_Specification_1.00.pdf) specifications, or at the [OpenGL ES 3.0](https://www.khronos.org/files/opengles3-quick-reference-card.pdf) and [OpenGL ES 2.0](https://www.khronos.org/files/opengles20-reference-card.pdf) quick reference cards.\n" \
    "See also the [Shadertoy/GLSL tutorial](https://www.shadertoy.com/view/Md23DV).\n" \
    "\n" \
    "### Running a shader of shadertoy.com\n" \
    "\n" \
    "1. In the \"Image Shader\" group, copy the code of the \"Image\" tab of the shader into \"Source\". If the shader has other tabs, copy the code of each one into the source of the group that has its name, \"Common\" or \"Buffer A\" to \"Buffer D\", and set the \"Input\" of each channel of each tab (see \"Common and Buffer tabs\" below).\n" \
    "2. Set \"Shader Language\" to \"WebGL 2\", then press \"Compile\". If there is an error, the line numbers in its messages are those of \"Source\", or of the tab that the message names.\n" \
    "3. Connect an image to each iChannel input that the shader uses, and set the filter and wrap parameters of that input as on the web site.\n" \
    "\n" \
    "A comment line `// Language: WebGL 2` (or `// Language: WebGL 1`) in the source sets \"Shader Language\" when the source is loaded from a file or a preset, pasted, or edited. Without this comment, \"Shader Language\" stays as it is, except when a preset is loaded: a preset without this comment is in WebGL 1. Undoing a paste brings back the source, but not \"Shader Language\".\n" \
    "\n" \
    "The differences with the web site are:\n" \
    "\n" \
    "* __Alpha:__ the alpha channel that the shader writes is kept in the output, where the web site shows an opaque image. Some shaders leave alpha to 0, and their image then disappears when it is merged over another one: add `fragColor.a = 1.;` at the end of `mainImage()`.\n" \
    "* __Inputs:__ the channels are 2D images. Cubemaps, volumes, the keyboard, the microphone and the VR function `mainVR()` are not supported. As on the web site, a channel without an input is black and opaque.\n" \
    "* __Time:__ `iTime` and `iFrame` follow the timeline, where the web site counts from the start of the playback. With feedback, they count from Start Frame (see below). `iTimeDelta` is always the duration of one frame.\n" \
    "* __Mouse:__ while \"Mouse Pressed\" is on, `iMouse.w` is positive at every frame, where on the web site it is positive only at the frame of the click.\n" \
    "* __Date:__ `iDate` is computed from \"Start Date\" and the timeline, not from the clock.\n" \
    "* __Sound:__ `iSampleRate` is always 44100.\n" \
    "* __Other names:__ `iCh0` to `iCh3` and `st_assert()` do not exist.\n" \
    "* __Variables:__ on the web site, the variables that the shader does not initialize are usually set to 0. Here their value depends on the graphics driver: initialize them.\n" \
    "* __Gamma correction:__ see \"Issues with Gamma correction\" below.\n" \
    "\n" \
    "### Image shaders\n" \
    "\n" \
    "Image shaders implement the `mainImage()` function in order to generate the procedural images by computing a color for each pixel. This function is expected to be called once per pixel, and it is responsibility of the host application to provide the right inputs to it and get the output color from it and assign it to the screen pixel. The prototype is:\n" \
    "\n" \
    "`void mainImage( out vec4 fragColor, in vec2 fragCoord );`\n" \
    "\n" \
    "where `fragCoord` contains the pixel coordinates for which the shader needs to compute a color. The coordinates are in pixel units, ranging from 0.5 to resolution-0.5, over the rendering surface, where the resolution is passed to the shader through the `iResolution` uniform (see below).\n" \
    "\n" \
    "The resulting color is gathered in `fragColor` as a four component vector.\n" \
    "\n" \
    "### Language:\n" \
    "\n" \
    "* __Preprocessor:__ `#` `#define` `#undef` `#if` `#ifdef` `#ifndef` `#else` `#elif` `#endif` `#error` `#pragma` `#extension` `#version` `#line`\n" \
    "* __Operators:__ `()` `+` `-` `!` `*` `/` `<` `>` `<=` `>=` `==` `!=` `&&` `||`, and the percent sign (integer modulo)\n" \
    "* __Comments:__ `//` `/*` `*/`\n" \
    "* __Types:__ void bool int float vec2 vec3 vec4 bvec2 bvec3 bvec4 ivec2 ivec3 ivec4 mat2 mat3 mat4 sampler2D\n" \
    "* __Function Parameter Qualifiers:__ ~~none~~, in, out, inout\n" \
    "* __Global Variable Qualifiers:__ const\n" \
    "* __Vector Components:__ .xyzw .rgba .stpq\n" \
    "* __Flow Control:__ if else for return break continue\n" \
    "* __Output:__ vec4 fragColor\n" \
    "* __Input:__ vec2 fragCoord\n" \
    "* __WebGL 2 only:__ uint uvec2 uvec3 uvec4, mat2x3 and the other non-square matrices, integer operators (remainder, shifts, and bitwise and, or, exclusive or, not), `switch`, arrays with initial values (`float a[3] = float[3](1., 2., 3.);`) and a `.length()`, integer constants such as `0xffu`\n" \
    "\n" \
    "\n" \
    "### Built-in Functions [(details)](http://www.shaderific.com/glsl-functions/)\n" \
    "\n" \
    "#### Angle and Trigonometry Functions\n" \
    "\n" \
    "* *type* radians (*type* degrees)\n" \
    "* *type* degrees (*type* radians)\n" \
    "* *type* sin (*type* angle)\n" \
    "* *type* cos (*type* angle)\n" \
    "* *type* tan (*type* angle)\n" \
    "* *type* asin (*type* x)\n" \
    "* *type* acos (*type* x)\n" \
    "* *type* atan (*type* y, *type* x)\n" \
    "* *type* atan (*type* y_over_x)\n" \
    "\n" \
    "#### Exponential Functions\n" \
    "\n" \
    "* *type* pow (*type* x, *type* y)\n" \
    "* *type* exp (*type* x)\n" \
    "* *type* log (*type* x)\n" \
    "* *type* exp2 (*type* x)\n" \
    "* *type* log2 (*type* x)\n" \
    "* *type* sqrt (*type* x)\n" \
    "* *type* inversesqrt (*type* x)\n" \
    "\n" \
    "#### Common Functions\n" \
    "\n" \
    "* *type* abs (*type* x)\n" \
    "* *type* sign (*type* x)\n" \
    "* *type* floor (*type* x)\n" \
    "* *type* ceil (*type* x)\n" \
    "* *type* fract (*type* x)\n" \
    "* *type* mod (*type* x, float y)\n" \
    "* *type* mod (*type* x, *type* y)\n" \
    "* *type* min (*type* x, *type* y)\n" \
    "* *type* min (*type* x, float y)\n" \
    "* *type* max (*type* x, *type* y)\n" \
    "* *type* max (*type* x, float y)\n" \
    "* *type* clamp (*type* x, *type* minV, *type* maxV)\n" \
    "* *type* clamp (*type* x, float minV, float maxV)\n" \
    "* *type* mix (*type* x, *type* y, *type* a)\n" \
    "* *type* mix (*type* x, *type* y, float a)\n" \
    "* *type* step (*type* edge, *type* x)\n" \
    "* *type* step (float edge, *type* x)\n" \
    "* *type* smoothstep (*type* a, *type* b, *type* x)\n" \
    "* *type* smoothstep (float a, float b, *type* x)\n" \
    "\n" \
    "#### Geometric Functions\n" \
    "\n" \
    "* float length (*type* x)\n" \
    "* float distance (*type* p0, *type* p1)\n" \
    "* float dot (*type* x, *type* y)\n" \
    "* vec3 cross (vec3 x, vec3 y)\n" \
    "* *type* normalize (*type* x)\n" \
    "* *type* faceforward (*type* N, *type* I, *type* Nref)\n" \
    "* *type* reflect (*type* I, *type* N)\n" \
    "* *type* refract (*type* I, *type* N,float eta)\n" \
    "\n" \
    "#### Matrix Functions\n" \
    "\n" \
    "* mat matrixCompMult (mat x, mat y)\n" \
    "\n" \
    "#### Vector Relational Functions\n" \
    "\n" \
    "* bvec lessThan(vec x, vec y)\n" \
    "* bvec lessThan(ivec x, ivec y)\n" \
    "* bvec lessThanEqual(vec x, vec y)\n" \
    "* bvec lessThanEqual(ivec x, ivec y)\n" \
    "* bvec greaterThan(vec x, vec y)\n" \
    "* bvec greaterThan(ivec x, ivec y)\n" \
    "* bvec greaterThanEqual(vec x, vec y)\n" \
    "* bvec greaterThanEqual(ivec x, ivec y)\n" \
    "* bvec equal(vec x, vec y)\n" \
    "* bvec equal(ivec x, ivec y)\n" \
    "* bvec equal(bvec x, bvec y)\n" \
    "* bvec notEqual(vec x, vec y)\n" \
    "* bvec notEqual(ivec x, ivec y)\n" \
    "* bvec notEqual(bvec x, bvec y)\n" \
    "* bool any(bvec x)\n" \
    "* bool all(bvec x)\n" \
    "* bvec not(bvec x)\n" \
    "\n" \
    "#### Texture Lookup Functions\n" \
    "\n" \
    "* vec4 texture2D(sampler2D sampler, vec2 coord )\n" \
    "* vec4 texture2D(sampler2D sampler, vec2 coord, float bias)\n" \
    "* vec4 textureCube(samplerCube sampler, vec3 coord)\n" \
    "* vec4 texture2DProj(sampler2D sampler, vec3 coord )\n" \
    "* vec4 texture2DProj(sampler2D sampler, vec3 coord, float bias)\n" \
    "* vec4 texture2DProj(sampler2D sampler, vec4 coord)\n" \
    "* vec4 texture2DProj(sampler2D sampler, vec4 coord, float bias)\n" \
    "* vec4 texture2DLodEXT(sampler2D sampler, vec2 coord, float lod)\n" \
    "* vec4 texture2DProjLodEXT(sampler2D sampler, vec3 coord, float lod)\n" \
    "* vec4 texture2DProjLodEXT(sampler2D sampler, vec4 coord, float lod)\n" \
    "* vec4 textureCubeLodEXT(samplerCube sampler, vec3 coord, float lod)\n" \
    "* vec4 texture2DGradEXT(sampler2D sampler, vec2 P, vec2 dPdx, vec2 dPdy)\n" \
    "* vec4 texture2DProjGradEXT(sampler2D sampler, vec3 P, vec2 dPdx, vec2 dPdy)\n" \
    "* vec4 texture2DProjGradEXT(sampler2D sampler, vec4 P, vec2 dPdx, vec2 dPdy)\n" \
    "* vec4 textureCubeGradEXT(samplerCube sampler, vec3 P, vec3 dPdx, vec3 dPdy)\n" \
    "\n" \
    "In WebGL 2, the functions above with a name that starts with texture2D or textureCube do not exist, and the lookup functions are:\n" \
    "\n" \
    "* vec4 texture(sampler2D sampler, vec2 coord)\n" \
    "* vec4 texture(sampler2D sampler, vec2 coord, float bias)\n" \
    "* vec4 textureLod(sampler2D sampler, vec2 coord, float lod)\n" \
    "* vec4 textureGrad(sampler2D sampler, vec2 P, vec2 dPdx, vec2 dPdy)\n" \
    "* vec4 textureProj(sampler2D sampler, vec3 coord)\n" \
    "* vec4 texelFetch(sampler2D sampler, ivec2 pixel, int lod)\n" \
    "* ivec2 textureSize(sampler2D sampler, int lod)\n" \
    "\n" \
    "#### WebGL 2 Functions\n" \
    "\n" \
    "* *type* sinh, cosh, tanh, asinh, acosh, atanh (*type* x)\n" \
    "* *type* trunc, round, roundEven (*type* x)\n" \
    "* *type* modf (*type* x, out *type* i)\n" \
    "* mat transpose (mat m), mat inverse (mat m), float determinant (mat m), mat outerProduct (vec c, vec r)\n" \
    "* bvec isnan (*type* x), bvec isinf (*type* x)\n" \
    "* floatBitsToInt, floatBitsToUint, intBitsToFloat, uintBitsToFloat\n" \
    "* packHalf2x16, unpackHalf2x16, packUnorm2x16, unpackUnorm2x16, packSnorm2x16, unpackSnorm2x16\n" \
    "\n" \
    "#### Function Derivatives\n" \
    "\n" \
    "* *type* dFdx( *type* x ), dFdy( *type* x )\n" \
    "* *type* fwidth( *type* p )\n" \
    "\n" \
    "\n" \
    "### How-to\n" \
    "\n" \
    "* __Use structs:__ `struct myDataType { float occlusion; vec3 color; }; myDataType myData = myDataType(0.7, vec3(1.0, 2.0, 3.0));`\n" \
    "* __Initialize arrays:__ arrays cannot be initialized in WebGL 1. In WebGL 2: `float a[2] = float[2](1., 2.);`\n" \
    "* __Do conversions:__ `int a = 3; float b = float(a);`\n" \
    "* __Do component swizzling:__ `vec4 a = vec4(1.0,2.0,3.0,4.0); vec4 b = a.zyyw;`\n" \
    "* __Access matrix components:__ `mat4 m; m[1] = vec4(2.0); m[0][0] = 1.0; m[2][3] = 2.0;`\n" \
    "\n" \
    "\n" \
    "### Be careful!\n" \
    "\n" \
    "* __the f suffix for floating point numbers:__ 1.0f is illegal in GLSL. You must use 1.0\n" \
    "* __saturate():__ saturate(x) doesn't exist in GLSL. Use clamp(x,0.0,1.0) instead\n" \
    "* __pow/sqrt:__ please don't feed sqrt() and pow() with negative numbers. Add an abs() or max(0.0,) to the argument\n" \
    "* __mod:__ please don't do mod(x,0.0). This is undefined in some platforms\n" \
    "* __variables:__ initialize your variables! Don't assume they'll be set to zero by default\n" \
    "* __functions:__ don't call your functions the same as some of your variables\n" \
    "\n" \
    "\n" \
    "### Shadertoy Inputs\n\n" \
    "Type | Name | Function | Description\n" \
    "--- | --- | --- | ---\n" \
    "vec3 | iResolution | image | The viewport resolution (z is pixel aspect ratio, usually 1.0)\n" \
    "float | iTime | image/sound | Current time in seconds\n" \
    "float | iTimeDelta | image | Time it takes to render a frame, in seconds\n" \
    "int | iFrame | image | Current frame (the frame number on the timeline, or from Start Frame with feedback)\n" \
    "float | iFrameRate | image | Number of frames per second (WebGL 2 only)\n" \
    "float | iChannelTime[" STRINGISE (NBINPUTS) "] | image | Time for channel (if video or sound), in seconds\n" \
    "vec3 | iChannelResolution[" STRINGISE (NBINPUTS) "] | image/sound | Input texture resolution for each channel\n" \
    "vec2 | iChannelOffset[" STRINGISE(NBINPUTS) "] | image | Input texture offset in pixel coords for each channel\n" \
    "vec4 | iMouse | image | xy = current pixel coords (if LMB is down). zw = click pixel\n" \
    "sampler2D | iChannel{i} | image/sound | Sampler for input textures i\n" \
    "vec4 | iDate | image/sound | Year, month, day, time in seconds in .xyzw\n" \
    "float | iSampleRate | image/sound | The sound sample rate (typically 44100)\n" \
    "vec2 | iRenderScale | image | The OpenFX render scale (e.g. 0.5,0.5 when rendering half-size) [OFX plugin only]\n" \
    "\n" \
    "### Shadertoy Outputs\n" \
    "For image shaders, fragColor is used as output channel. Its alpha channel is the alpha channel of the output image: set it to 1.0 for an opaque image.\n" \
    "\n" \
    "For sound shaders, the mainSound() function returns a vec2 containing the left and right (stereo) sound channel wave data.\n" \
    "\n" \
    "### OpenFX extensions to Shadertoy\n" \
    "\n" \
    "Shadertoy was extended to:\n" \
    "\n" \
    "* Expose shader parameters as uniforms, which are presented as OpenFX parameters.\n" \
    "* Provide the description and help for these parameters directly in the GLSL code.\n" \
    "* Add a default uniform containing the render scale. In OpenFX, a render scale of 1 means that the image is rendered at full resolution, 0.5 at half resolution, etc. This can be used to scale parameter values so that the final aspect does not depend on the render scale. For example, a blur size parameter given in pixels at full resolution would have to be multiplied by the render scale.\n" \
    "* Add a default uniform containing the offset of the processed texture with respect to the position of the origin.\n" \
    "\n" \
    "The extensions are:\n" \
    "\n" \
    "* The pre-defined `iRenderScale` uniform contains the current render scale. Basically all pixel sizes must be multiplied by the renderscale to get a scale-independent effect. For compatibility with Shadertoy, the first line that starts with `const vec2 iRenderScale` is ignored (the full line should be `const vec2 iRenderScale = vec2(1.,1.);`).\n" \
    "* The pre-defined `iChannelOffset` uniform contains the texture offset for each channel relative to channel 0. For compatibility with Shadertoy, the first line that starts with `const vec2 iChannelOffset` is ignored (the full line should be `const vec2 iChannelOffset[4] = vec2[4]( vec2(0.,0.), vec2(0.,0.), vec2(0.,0.), vec2(0.,0.) );`).\n" \
    "* The shader may define additional uniforms, which should have a default value, as in `uniform vec2 blurSize = vec2(5., 5.);`.\n" \
    "  These uniforms can be made available as OpenFX parameters using settings in the 'Extra parameters' group, which can be set automatically using the 'Auto. Params' button (automatic parameters are only updated if the node is connected to a Viewer).\n" \
    "  A parameter label and help string can be given in the comment on the same line. The help string must be in parenthesis.\n" \
    "  `uniform vec2 blurSize = vec2(5., 5.); // Blur Size (The blur size in pixels.)`\n" \
    "  min/max values can also be given after a comma. The strings must be exactly `min=` and `max=`, without additional spaces, separated by a comma, and the values must have the same dimension as the uniform:\n" \
    "  `uniform vec2 blurSize = vec2(5., 5.); // Blur Size (The blur size in pixels.), min=(0.,0.), max=(1000.,1000.)`\n" \
    "* The following comment line placed in the shader gives a label and help string to input 1 (the comment must be the only thing on the line):\n" \
    "  `// iChannel1: Noise (A noise texture to be used for random number calculations. The texture should not be frame-varying.)`\n" \
    "* This one also sets the filter and wrap parameters:\n" \
    "  `// iChannel0: Source (Source image.), filter=linear, wrap=clamp`\n" \
    "* The following comment line sets the \"Shader Language\" parameter when the source is loaded, pasted or edited (possible values are WebGL 1 and WebGL 2):\n" \
    "  `// Language: WebGL 2`\n" \
    "* These comment lines make a channel read a buffer, and start a tab in a file (see \"Common and Buffer tabs\" below):\n" \
    "  `// iChannel0: Buffer A, filter=nearest, wrap=clamp`\n" \
    "  `// Tab: Buffer A`\n" \
    "* And this one sets the output bounding box (possible values are Default, Union, Intersection, and iChannel0 to iChannel3):\n" \
    "  `// BBox: iChannel0`\n" \
    "\n" \
    "### Converting a Shadertoy for use in OpenFX\n" \
    "\n" \
    "To better understand how to modify a Shadertoy for OpenFX, let use take the simple [Gaussian blur](https://www.shadertoy.com/view/XdfGDH) example, which is also available as a preset in the Shadertoy node.\n" \
    "\n" \
    "In Natron, create a new project, create a Shadertoy node, connect the input 1 of the Viewer to the output of the Shadertoy node. This should give you a blurry color image that corresponds to the default Shadertoy source code. The Shadertoy node should have four inputs, named \"iChannel0\" to \"iChannel3\".\n" \
    "\n" \
    "In the Shadertoy node parameters, open the \"Image Shader\" group. You should see the GLSL source code. Now in the \"Load from Preset\" choice, select \"Blur/Gaussian Blur\". The viewer should display a black image, but you should also notice that the Shadertoy node now has two visible inputs: \"Source\" and \"Modulate\" (on hosts that do not let a plug-in rename its inputs, these inputs are still called iChannel0 and iChannel1). Create a Read node that reads a still image or a video, and connect it to the \"Source\" input. A blurred version of the image should now appear in the viewer. You should also notice that two parameters appeared at the top of the parameters for the Shadertoy node: \"Size\" and \"Modulate\". Play with the \"Size\" parameter and see how it affects the blur size (you may have to zoom on the image to see precisely the effect).\n" \
    "\n" \
    "Now let us examine the modifications that were brought to the [original GLSL code](https://www.shadertoy.com/view/XdfGDH):\n" \
    "\n" \
    "These three comment lines describe the label, filter, and wrap parameters for each input, as well as the size of the output bounding box (also called \"region of definition\"):\n" \
    "\n" \
    "    // iChannel0: Source, filter=linear, wrap=clamp\n" \
    "    // iChannel1: Modulate (Image containing a factor to be applied to the Blur size in the first channel), filter=linear, wrap=clamp\n" \
    "    // BBox: iChannel0\n" \
    "\n" \
    "Two constant global variables were added, which are ignored by the Shadertoy plugin, so that you can still copy-and-paste the source code in Shadertoy 0.8.8 and it still works (unfortunately, it does not work anymore with later versions of Shadertoy). You can safely ignore these:\n" \
    "\n" \
    "    const vec2 iRenderScale = vec2(1.,1.);\n" \
    "    const vec2 iChannelOffset[4] = vec2[4]( vec2(0.,0.), vec2(0.,0.), vec2(0.,0.), vec2(0.,0.) );\n" \
    "\n" \
    "Then the uniform section gives the list of what will appear as OpenFX parameters, together with their default value, label, help string, and default range. Note that in the original Shadertoy code, the blur size was a constant hidden inside the code. Finding out the parameters of a Shadertoy requires precise code inspection. If you modify this part of the code, pressing the \"Auto. Params\" button will apply these changes to the OpenFX parameters:\n" \
    "\n" \
    "    uniform float size = 10.; // Size (Size of the filter kernel in pixel units. The standard deviation of the corresponding Gaussian is size/2.4.), min=0., max=21.\n" \
    "    uniform bool perpixel_size = false; // Modulate (Modulate the blur size by multiplying it by the first channel of the Modulate input)\n" \
    "\n" \
    "\n" \
    "In the `mainImage` function, which does the processing, we compute the `mSize` and `kSize` variables, which are the kernel size and mask size for that particular algorithm, from the \"Size\" parameter, multiplied by the render scale to get a scale-invariant effect. If the \"Modulate\" check box is on, we also multiply the size by the value found in the first channel (which is red, not alpha) of the \"Modulate\" input, which is in the iChannel1 texture according to the comments at the beginning of the source code. This can be use to modulate the blur size depending on the position in the image. The \"Modulate\" input may be for example connected to the output of a Roto node (with the \"R\" checkbox checked in the Roto node). Since the Roto output may not have the same size and origin as the Source image, we take care of these by using the iChannelOffset and iChannelResolution values for input 1.\n" \
    "\n" \
    "    float fSize = size * iRenderScale.x;\n" \
    "    if (perpixel_size) {\n" \
    "      fSize *= texture2D(iChannel1, (fragCoord.xy-iChannelOffset[1].xy)/iChannelResolution[1].xy).x;\n" \
    "    }\n" \
    "    int kSize = int(min(int((fSize-1)/2), KSIZE_MAX));\n" \
    "    int mSize = kSize*2+1;\n" \
    "\n" \
    "In the rest of the code, the only difference is that the blur size is not constant and equal to 7, but comes from the fSize variable:\n" \
    "\n" \
    "    float sigma = fSize / 2.4;\n" \
    "\n" \
    "### Issues with Gamma correction\n" \
    "\n" \
    "OpenGL processing supposes all textures are linear, i.e. not gamma-compressed. This for example about bilinear interpolation on textures: this only works if the intensities are represented linearly. So a proper OpenGL rendering pipe should in principle:\n" \
    "\n" \
    "1. Convert all textures to a linear representation (many 8-bit textures are gamma-compressed)\n" \
    "2. Render with OpenGL\n" \
    "3. Gamma-compress the linear framebuffer for display\n" \
    "\n" \
    "When processing floating-point buffers in OpenFX, the color representation is usually linear, which means that the OpenFX host usually performs steps 1 and 3 anyway (Natron does): the images given to an OpenFX plugins are in linear color space, and their output is also supposed to be linear.\n" \
    "\n" \
    "However, many OpenGL applications, including Shadertoy and most games, skip steps 1 and 3 (mainly for performance issue): they process gamma-compressed textures as if they were linear, and sometimes have to boost their output by gamma compression so that it looks nice on a standard display (which usually accepts a sRGB-compressed framebuffer).\n" \
    "\n" \
    "This is why many shaders from Shadertoy convert their output from linear to sRGB or gamma=2.2, see for example the `srgb2lin` and `lin2srgb` functions in https://www.shadertoy.com/view/XsfXzf . These conversions *must* be removed when using the shader in OpenFX.\n" \
    "\n" \
    "An alternative solution would be to convert all Shadertoy inputs from linear to sRGB, and convert back all outputs to linear, either inside the Shadertoy node, or using external conversion nodes (such as OCIOColorSpace). But this is a bad option, because this adds useless processing. Removing the srgb2lin and lin2srgb conversions from the shader source is a much better option (these functions may have different names, or there may simply be operations line `pow(c,vec3(2.2))` and/or `pow(c,vec3(1./2.2))` in the GLSL code).\n" \
    "\n" \
    "As an example, take a look at the changes made to the [Barrel Blur Chroma](https://www.shadertoy.com/view/XssGz8) Shadertoy: the OpenFX version is available as a preset in the Shadertoy node as \"Effects/Barrel Blur Chroma\". When it was converted to OpenFX, all gamma compression and decompression operations were identified and removed.\n" \
    "\n" \
    "### Common and Buffer tabs\n" \
    "\n" \
    "A shader of shadertoy.com may have a Common tab, whose code comes before that of all the other tabs, and four buffers, Buffer A to Buffer D. A buffer is an image that the other tabs can read. For each frame, the tabs are rendered in the order Buffer A, Buffer B, Buffer C, Buffer D, Image. A buffer that Image does not use, directly or through another buffer, is not rendered.\n" \
    "\n" \
    "In the \"Image Shader\" group:\n" \
    "\n" \
    "* Each tab has a source: \"Source\" for Image, and one in each of the groups \"Common\", \"Buffer A\", \"Buffer B\", \"Buffer C\" and \"Buffer D\". A buffer without a source does not exist, and is read as black.\n" \
    "* In each tab, the \"Input\" of iChannel0 to iChannel3 is an input of the node or a buffer. It is next to the filter and the wrap mode of this channel, and is visible if the code uses the channel. On the web site, click on a tab to see what its channels read.\n" \
    "\n" \
    "A comment line in the source of the tab can set the input, the filter and the wrap mode of a channel. It is read when a file or a preset is loaded, and by \"Reload\" and \"Auto. Params\":\n" \
    "\n" \
    "    // iChannel0: Buffer A, filter=nearest, wrap=clamp\n" \
    "    // iChannel1: iChannel2\n" \
    "\n" \
    "Here, iChannel0 reads Buffer A, and iChannel1 reads the third input of the node. A new shader, from \"Load from File\" or \"Load from Preset\", replaces everything: a channel without this comment reads the input of the node that has its number, and a buffer is read with the linear filter and the clamp wrap mode if the comment does not give them. \"Reload\" and \"Auto. Params\" change only what a comment gives, and keep what was set by hand. A comment that gives a channel another input also gives it the default filter and wrap mode of that input. If the file no longer has a buffer, \"Reload\" makes the channels that read it those of a new shader. BBox always keeps its value if no comment gives it.\n" \
    "\n" \
    "A comment in Common is for the channels of all the tabs that have no comment of their own. If the buffer that a comment names has no source, the channel reads the input of the node, and the name is the label of that input. Selecting an input of the node for a channel enables that input.\n" \
    "\n" \
    "A file, or a preset, can hold all the tabs. Each one starts with a line that names it:\n" \
    "\n" \
    "    // Tab: Common\n" \
    "    // Tab: Buffer A\n" \
    "    // Tab: Image\n" \
    "\n" \
    "The text before the first of these lines belongs to Common, with its comments on the channels. A line that starts with `// Tab:` counts even inside a comment `/* */`. Loading a file replaces all the tabs: a file without these lines is the Image tab, and the other tabs are emptied. These lines only work in a file: in a source, they are comments.\n" \
    "\n" \
    "The limits are:\n" \
    "\n" \
    "* __Inputs:__ all the tabs share the four inputs of the node.\n" \
    "* __Same image in two channels:__ if two channels of a tab read the same image, both have the filter and the wrap mode of the last one.\n" \
    "* __Extra parameters:__ a uniform that has the same name in several tabs is one parameter. It must have the same type in all of them.\n" \
    "* __Size:__ a buffer has the size of `iResolution`. It is made of 32-bit floating-point numbers that are not limited to the range 0 to 1, and its alpha channel is kept. A host that renders an image in several parts renders the buffers again for each part. A buffer takes 16 bytes per pixel, and a third more if a tab reads it with a mipmap filter. A shader with feedback keeps two images of each buffer. The CPU renderer takes more: with four buffers, a render of a 4096x2160 image took 1.1 to 1.5 GB, where the Image tab alone took 0.25 GB, and each render that a host runs in parallel takes its own.\n" \
    "\n" \
    "#### Feedback: the image of the previous frame\n" \
    "\n" \
    "A buffer that reads itself, or a buffer after it, reads the image of the previous frame. Simulations, trails and accumulations work this way. The image of a frame then depends on all the frames before it:\n" \
    "\n" \
    "* __Start Frame__ is the first frame of the buffers. They are black and transparent before it. `iFrame` and `iTime` count from it, and the output is black and transparent before it.\n" \
    "* __Playing forward__ computes one frame at a time, from the buffers that were kept. A host that renders several frames at once, as Natron's viewer does, may ask for them out of order: some are then computed again, more of them with OpenGL than on the CPU, and playing is slower. When it writes files, and if no buffer reads an input, Natron renders one frame at a time, in order, so that no frame is computed twice. For a very small shader, this can take longer than several frames at once. After a jump, a step backward or a change of a parameter, and at the first frame that a render farm gives to a computer, all the frames from Start Frame are computed again. The image of a frame is the same in any order. Each frame reads the parameters, the mouse and the inputs of the node at its own time.\n" \
    "* __Max Replay__ is the most frames that one render may compute before its own. Beyond it, the render stops with an error: set Max Replay higher, set Start Frame closer, or, if no buffer reads an input of the node, render the frames in order. A jump, or a part of a render farm's job that starts far from Start Frame, can thus give this error where playing from Start Frame does not.\n" \
    "* __Reset Buffers__ frees the buffers that are kept, and computes them again.\n" \
    "\n" \
    "If a buffer of such a shader reads an input of the node, the buffers are kept only during the render of a sequence, since the input may have changed. In a viewer, and in a host that renders each frame as a sequence, as Natron does, every frame is computed from Start Frame again: this takes longer and longer. On a busy Mac, with an input image of 1920x1080 pixels, frame 500 took 5 to 8 seconds in Natron, and half a second without the input. Every frame that is more than Max Replay frames after Start Frame is then an error. Set Start Frame close to the frames that you need, or let only Image read the inputs.\n" \
    "\n" \
    "Two graphics cards, or the GPU and the CPU, round numbers differently. A simulation that amplifies small differences may look different on each, and at each render scale: render all its frames on the same kind of computer.\n" \
    "\n" \
    "### Default textures and videos\n" \
    "\n" \
    "The default shadertoy textures and videos are available from the [Shadertoy](http://www.shadertoy.com) web site. In order to mimic the behavior of each shader, download the corresponding textures or videos and connect them to the proper input.\n" \
    "\n" \
    "- Textures: [tex00](https://www.shadertoy.com/presets/tex00.jpg),  [tex01](https://www.shadertoy.com/presets/tex01.jpg),  [tex02](https://www.shadertoy.com/presets/tex02.jpg),  [tex03](https://www.shadertoy.com/presets/tex03.jpg),  [tex04](https://www.shadertoy.com/presets/tex04.jpg),  [tex05](https://www.shadertoy.com/presets/tex05.jpg),  [tex06](https://www.shadertoy.com/presets/tex06.jpg),  [tex07](https://www.shadertoy.com/presets/tex07.jpg),  [tex08](https://www.shadertoy.com/presets/tex08.jpg),  [tex09](https://www.shadertoy.com/presets/tex09.jpg),  [tex10](https://www.shadertoy.com/presets/tex10.png),  [tex11](https://www.shadertoy.com/presets/tex11.png),  [tex12](https://www.shadertoy.com/presets/tex12.png),  [tex14](https://www.shadertoy.com/presets/tex14.png),  [tex15](https://www.shadertoy.com/presets/tex15.png),  [tex16](https://www.shadertoy.com/presets/tex16.png),  [tex17](https://www.shadertoy.com/presets/tex17.jpg),  [tex18](https://www.shadertoy.com/presets/tex18.jpg),  [tex19](https://www.shadertoy.com/presets/tex19.png),  [tex20](https://www.shadertoy.com/presets/tex20.jpg),  [tex21](https://www.shadertoy.com/presets/tex21.png).\n" \
    "- Videos: [vid00](https://www.shadertoy.com/presets/vid00.ogv),  [vid01](https://www.shadertoy.com/presets/vid01.webm),  [vid02](https://www.shadertoy.com/presets/vid02.ogv),  [vid03](https://www.shadertoy.com/presets/vid03.webm).\n" \
    "- Cubemaps: [cube00_0](https://www.shadertoy.com/presets/cube00_0.jpg),  [cube01_0](https://www.shadertoy.com/presets/cube01_0.png),  [cube02_0](https://www.shadertoy.com/presets/cube02_0.jpg),  [cube03_0](https://www.shadertoy.com/presets/cube03_0.png),  [cube04_0](https://www.shadertoy.com/presets/cube04_0.png),  [cube05](https://www.shadertoy.com/presets/cube05_0.png)"

#define kPluginIdentifier "net.sf.openfx.Shadertoy"
// History:
// 1.0: initial version
// 1.1: the Output components are always supported ones (RGBA or Alpha): with an RGB (or other) iChannel0,
//      the Output is RGBA (opaque for RGB, as Natron made it), instead of the unsupported RGB; the Output
//      components are only set in the general context, since the plug-in cannot change them in the filter
//      and generator contexts (issue #217);
//      a Format value that is not an option (a corrupt project) leaves the format size and PAR as they are (#506);
//      in the general context, the time domain is the union of the frame ranges of the connected iChannels (all
//      optional), the spec's rule applied to them; a host that follows the OFX spec made it infinite; with no input
//      connected, the host decides (Natron#3010);
//      Shader Language: WebGL 2 shaders, compiled as GLSL 3.30 (the default is WebGL 1, as before);
//      iFrame is the frame number (it was always 0);
//      a channel without an input is black (iChannel1 to iChannel3 showed the image of iChannel0);
//      the CPU render writes an Alpha Output, and images whose rows are padded (it failed);
//      the tabs Common and Buffer A to D (Image alone renders as before)
#define kPluginVersionMajor 1 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 1 // Increment this when you have fixed a bug or made it faster.

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false


#define kShaderInputsHint \
    "Shader Inputs:\n" \
    "uniform vec3      iResolution;           // viewport resolution (in pixels)\n" \
    "uniform float     iTime;           // shader playback time (in seconds)\n" \
    "uniform float     iTimeDelta;            // render time (in seconds)\n" \
    "uniform float     iFrameRate;            // number of frames per second (WebGL 2 only)\n" \
    "uniform int       iFrame;                // shader playback frame\n" \
    "uniform float     iChannelTime[" STRINGISE (NBINPUTS) "];       // channel playback time (in seconds)\n" \
    "uniform vec3      iChannelResolution[" STRINGISE (NBINPUTS) "]; // channel resolution (in pixels)\n" \
    "uniform vec2      iChannelOffset[" STRINGISE (NBINPUTS) "]; // channel texture offset relative to iChannel0 (in pixels)\n" \
    "uniform vec4      iMouse;                // mouse pixel coords. xy: current (if MLB down), zw: click\n" \
    "uniform samplerXX iChannel0..3;          // input channel. XX = 2D/Cube\n" \
    "uniform vec4      iDate;                 // (year, month, day, time in seconds)\n" \
    "uniform float     iSampleRate;           // sound sample rate (i.e., 44100)\n" \
    ""
#define kParamBBox "bbox"
#define kParamBBoxLabel "Output Bounding Box"
#define kParamBBoxHint "What to use to produce the output image's bounding box. If no selected input is connected, use the project size."
#define kParamBBoxOptionDefault "Default", "Default bounding box (project size).", "default"
#define kParamBBoxOptionFormat "Format", "Use a pre-defined image format.", "format"
//#define kParamBBoxOptionSize "Size", "Use a specific extent (size and offset).", "size"
#define kParamBBoxOptionUnion "Union", "Union of all connected inputs.", "union"
#define kParamBBoxOptionIntersection "Intersect", "Intersection of all connected inputs.", "intersection"
#define kParamBBoxOptionIChannel "iChannel"
#define kParamBBoxOptionIChannelHint "Bounding box of iChannel"
#define kParamBBoxOptionIChannelEnum "iChannel"

#define kParamFormat kNatronParamFormatChoice
#define kParamFormatLabel "Format"
#define kParamFormatHint "The output format."

#define kParamFormatSize kNatronParamFormatSize
#define kParamFormatSizeLabel "Size"
#define kParamFormatSizeHint "The output dimensions of the image in pixels."

#define kParamFormatPAR kNatronParamFormatPar
#define kParamFormatPARLabel "Pixel Aspect Ratio"
#define kParamFormatPARHint "Output pixel aspect ratio."

#define kGroupImageShader "imageShaderGroup"
#define kGroupImageShaderLabel "Image Shader"

#define kParamImageShaderFileName "imageShaderFileName"
#define kParamImageShaderFileNameLabel "Load from File"
#define kParamImageShaderFileNameHint "Load the source from the given file. The file contents is only loaded once. Press the \"Reload\" button to load again the same file. A file may have several tabs, each after a line \"// Tab: Common\", \"// Tab: Buffer A\" (to D) or \"// Tab: Image\". It replaces all the tabs: without these lines, it is the Image tab, and the others are emptied. The channels without a comment \"// iChannel0: ...\" read the input that has their number, with the default filter and wrap mode. \"Reload\" keeps what was set by hand for them."

#define kParamImageShaderReload "imageShaderReload"
#define kParamImageShaderReloadLabel "Reload"
#define kParamImageShaderReloadHint "Reload the source from the given file. This changes only the inputs, the filters and the wrap modes that its comments give, and keeps those that were set by hand. A channel that read a buffer that the file no longer has reads the input that has its number."

#define kParamImageShaderPresetDir "imageShaderPresetDir"
#define kParamImageShaderPresetDirLabel "Presets Directory"
#define kParamImageShaderPresetDirHint "The directory where presets are located. There must be a \"Shadertoy.txt\" file in this directory to give the list of presets (see the default presets directory for an example). The default textures are located in \"PRESETS_DIR\"."

#define kParamImageShaderPreset "imageShaderPreset"
#define kParamImageShaderPresetLabel "Load from Preset"
#define kParamImageShaderPresetHint "Load the source from the preset. The default textures are located in \"PRESETS_DIR\", and more presets can be added by editing \"Shadertoy.txt\" in the Presets Directory."

#define kParamImageShaderSource "imageShaderSource"
#define kParamImageShaderSourceLabel "Source"
#define kParamImageShaderSourceHint "Image shader.\n\n" kShaderInputsHint

// the other tabs: a group each, with its source, and the channels of the buffers
#define kGroupCommon "commonGroup"
#define kParamCommonSource "commonSource"
#define kParamCommonSourceHint "The code of the Common tab, which comes before the code of every other tab."
#define kParamBufferSourceHint "The code of this buffer, an image that the tabs can read: select it as the \"Input\" of one of their channels. It has the size of iResolution and is made of 32-bit floating-point numbers, alpha included. Without code, there is no such buffer. A buffer that reads itself or a later buffer reads the image of the previous frame: see \"Start Frame\".\n\nSee \"Source\" for the inputs of the shader."

// Only if a buffer reads the image of the previous frame
#define kParamStartFrame "startFrame"
#define kParamStartFrameLabel "Start Frame"
#define kParamStartFrameHint "The first frame of the buffers, when a buffer reads the image of the previous frame. The buffers are black and transparent before it. iFrame and iTime count from it. Before this frame, the output is black and transparent."
#define kParamMaxReplay "maxReplay"
#define kParamMaxReplayLabel "Max Replay"
#define kParamMaxReplayHint "The most frames that one render may compute before its own, when a buffer reads the image of the previous frame. Playing forward computes one frame at a time. After a jump or a change of a parameter, and at the first frame that a render farm gives to a computer, all the frames from Start Frame are computed again. If there are more than this, the render stops with an error: set this higher, or set Start Frame closer (the image then changes: the buffers start there).\n\nIf a buffer reads an input of the node, most hosts compute all the frames from Start Frame again at every frame, also when playing forward: set Start Frame close to the frames that you need."
#define kParamResetBuffers "resetBuffers"
#define kParamResetBuffersLabel "Reset Buffers"
#define kParamResetBuffersHint "Free the images of the buffers that are kept for the next frame, and compute them again from Start Frame. This gives back their memory. It is also of use if the image is not up to date, for example if the host did not tell that an input has changed."

#define kParamShaderLanguage "shaderLanguage"
#define kParamShaderLanguageLabel "Shader Language"
#define kParamShaderLanguageHint "The language of the shader source. The shaders of shadertoy.com are written in WebGL 2. The presets are in WebGL 1: loading a preset sets this to WebGL 1, except if its source contains a comment \"// Language: WebGL 2\". Such a comment also sets the language when the source is loaded from a file, pasted or edited."
#define kParamShaderLanguageOptionWebGL1 "WebGL 1", "GLSL ES 1.00, the language of shadertoy.com until the end of 2016, and of the presets.", "webgl1"
#define kParamShaderLanguageOptionWebGL2 "WebGL 2", "GLSL ES 3.00, the language of shadertoy.com today (texelFetch, textureLod, integers and bit operations, switch...). Requires OpenGL 3.3 or later (always available on macOS).", "webgl2"

#define kParamImageShaderCompile "imageShaderCompile"
#define kParamImageShaderCompileLabel "Compile"
#define kParamImageShaderCompileHint "Compile the image shader."

// parameter to trigger a new render and make sure the shader is compiled
#define kParamImageShaderTriggerRender "imageShaderTriggerRender"

// parameter used to trigger an InstanceChanged once the Shader was compiled in the render function and parameters were updated
#define kParamImageShaderParamsUpdated "imageShaderParamsUpdated"

#define kParamAuto "autoParams"
#define kParamAutoLabel "Auto. Params"
#define kParamAutoHint "Automatically set the parameters from the shader source next time image is rendered. May require clicking twice, depending on the OpenFX host. Also reset the extra parameters to their default value. The inputs, the filters, the wrap modes and the labels of the channels change only if a comment in the source gives them."

#define kParamResetParams "resetParams"
#define kParamResetParamsLabel "Reset Params Values"
#define kParamResetParamsHint "Set all the extra parameters to their default values, as set automatically by the \"Auto. Params\", or in the \"Extra Parameters\" group."


#define kParamImageShaderDefault                            \
    "// iChannel0: Source (Source image.), filter=linear, wrap=clamp\n" \
    "// BBox: iChannel0\n" \
    "\n" \
    "const vec2 iRenderScale = vec2(1.,1.); // Render Scale (The size of a full-resolution pixel).\n" \
    "uniform float amplitude = 0.5; // Amplitude (The amplitude of the xy sine wave), min=0., max=1.\n" \
    "uniform float size = 50.; // Size (The period of the xy sine wave), min = 0., max = 200.\n" \
    "\n" \
    "void mainImage( out vec4 fragColor, in vec2 fragCoord )\n" \
    "{\n"                                                       \
    "    vec2 uv = fragCoord.xy / iResolution.xy;\n"            \
    "    vec3 sinetex = vec3(0.5+0.5*amplitude*sin(fragCoord.x/(size*iRenderScale.x)),\n" \
    "                        0.5+0.5*amplitude*sin(fragCoord.y/(size*iRenderScale.y)),\n" \
    "                        0.5+0.5*sin(iTime));\n" \
    "    fragColor = vec4(amplitude*sinetex + (1. - amplitude)*texture( iChannel0, uv ).xyz,1.0);\n"  \
    "}"

// mouse parameters, see:
// https://www.shadertoy.com/view/Mss3zH
// https://www.shadertoy.com/view/4sf3RN
// https://www.shadertoy.com/view/XsGSDz
#define kParamMouseParams "mouseParams"
#define kParamMouseParamsLabel "Mouse Params."
#define kParamMouseParamsHint "Enable mouse parameters."

#define kParamMousePosition "mousePosition"
#define kParamMousePositionLabel "Mouse Pos."
#define kParamMousePositionHint "Mouse position, in pixels. Gets mapped to the xy components of the iMouse input. Note that in the web version of Shadertoy, the y coordinate goes from 1 to height."

#define kParamMouseClick "mouseClick"
#define kParamMouseClickLabel "Click Pos."
#define kParamMouseClickHint "Mouse click position, in pixels. The zw components of the iMouse input contain mouseClick if mousePressed is checked, else -mouseClick. The default is (1.,1.)"

#define kParamMousePressed "mousePressed"
#define kParamMousePressedLabel "Mouse Pressed"
#define kParamMousePressedHint "When checked, the zw components of the iMouse input contain mouseClick, else they contain -mouseClick. If the host does not support animating this parameter, use negative values for mouseClick to emulate a released mouse button."

#define kParamDate "startDate"
#define kParamDateLabel "Start Date"
#define kParamDateHint "The date (yyyy,mm,dd,s) corresponding to frame 0. The month starts at 0 for january, the day starts at 1, and the seconds start from 0 at midnight and should be at most 24*60*60=86400. December 28, 1895 at 10:30 would thus the be (1895,11,28,37800)."

#define kGroupExtraParameters "extraParametersGroup"
#define kGroupExtraParametersLabel "Extra Parameters"
#define kGroupExtraParametersHint "Description of extra parameters (a.k.a. uniforms) used by the shader source. Note that these parameters must be explicitly declared as uniforms in the shader (to keep compatibility with shadertoy, they may also have a default value set in the shader source)."

#define kGroupParameter "extraParameterGroup"
#define kGroupParameterLabel "Param "

#define kParamCount "paramCount"
#define kParamCountLabel "No. of Params"
#define kParamCountHint "Number of extra parameters."

#define kParamType "paramType" // followed by param number
#define kParamTypeLabel "Type"
#define kParamTypeHint "Type of the parameter."
#define kParamTypeOptionNone "none", "No parameter.", "none"
#define kParamTypeOptionBool "bool", "Boolean parameter (checkbox).", "bool"
#define kParamTypeOptionInt "int", "Integer parameter.", "int"
#define kParamTypeOptionFloat "float", "Floating-point parameter.", "float"
#define kParamTypeOptionVec2 "vec2", "2D floating-point parameter (e.g. position).", "vec2"
#define kParamTypeOptionVec3 "vec3", "3D floating-point parameter (e.g. 3D position or RGB color).", "vec3"
#define kParamTypeOptionVec4 "vec4", "4D floating-point parameter (e.g. RGBA color).", "vec4"

#define kParamName "paramName" // followed by param number
#define kParamNameLabel "Name"
#define kParamNameHint "Name of the parameter, as used in the shader."

#define kParamLabel "paramLabel" // followed by param number
#define kParamLabelLabel "Label"
#define kParamLabelHint "Label of the parameter, as displayed in the user interface."

#define kParamHint "paramHint" // followed by param number
#define kParamHintLabel "Hint"
#define kParamHintHint "Help for the parameter."

#define kParamValue "paramValue"
#define kParamValueBool kParamValue "Bool" // followed by param number
#define kParamValueInt kParamValue "Int" // followed by param number
#define kParamValueFloat kParamValue "Float" // followed by param number
#define kParamValueVec2 kParamValue "Vec2" // followed by param number
#define kParamValueVec3 kParamValue "Vec3" // followed by param number
#define kParamValueVec4 kParamValue "Vec4" // followed by param number
#define kParamValueLabel "Value" // followed by param number
#define kParamValueHint "Value of the parameter."

#define kParamDefault "paramDefault"
#define kParamDefaultBool kParamDefault "Bool" // followed by param number
#define kParamDefaultInt kParamDefault "Int" // followed by param number
#define kParamDefaultFloat kParamDefault "Float" // followed by param number
#define kParamDefaultVec2 kParamDefault "Vec2" // followed by param number
#define kParamDefaultVec3 kParamDefault "Vec3" // followed by param number
#define kParamDefaultVec4 kParamDefault "Vec4" // followed by param number
#define kParamDefaultLabel "Default" // followed by param number
#define kParamDefaultHint "Default value of the parameter."

#define kParamMin "paramMin"
#define kParamMinInt kParamMin "Int" // followed by param number
#define kParamMinFloat kParamMin "Float" // followed by param number
#define kParamMinVec2 kParamMin "Vec2" // followed by param number
#define kParamMinLabel "Min" // followed by param number
#define kParamMinHint "Min value of the parameter."

#define kParamMax "paramMax"
#define kParamMaxInt kParamMax "Int" // followed by param number
#define kParamMaxFloat kParamMax "Float" // followed by param number
#define kParamMaxVec2 kParamMax "Vec2" // followed by param number
#define kParamMaxLabel "Max" // followed by param number
#define kParamMaxHint "Max value of the parameter."

#define kParamInputFilter "mipmap"
#define kParamInputFilterLabel "Filter"
#define kParamInputFilterHint "Texture filter for this input."
#define kParamInputFilterOptionNearest "Nearest", "MIN/MAG = GL_NEAREST/GL_NEAREST", "nearest"
#define kParamInputFilterOptionLinear "Linear", "MIN/MAG = GL_LINEAR/GL_LINEAR", "linear"
#define kParamInputFilterOptionMipmap "Mipmap", "MIN/MAG = GL_LINEAR_MIPMAP_LINEAR/GL_LINEAR", "mipmap"
#define kParamInputFilterOptionAnisotropic "Anisotropic", "Mipmap with anisotropic filtering. Available with GPU if supported (check for the presence of the GL_EXT_texture_filter_anisotropic extension in the Renderer Info) and with \"softpipe\" CPU driver.", "anisotropic"

#define kParamInputWrap "wrap"
#define kParamInputWrapLabel "Wrap", "Texture wrap parameter for this input."
#define kParamInputWrapOptionRepeat "Repeat", "WRAP_S/T = GL_REPEAT", "repeat"
#define kParamInputWrapOptionClamp "Clamp", "WRAP_S/T = GL_CLAMP_TO_EDGE", "clamp"
#define kParamInputWrapOptionMirror "Mirror", "WRAP_S/T = GL_MIRRORED_REPEAT", "mirror"

// the input, the filter and the wrap mode of iChannel0..3 in the Image tab, followed by the channel number; for the
// buffers, see tabParamName()
#define kParamInputSource "inputSource"
#define kParamInputSourceLabel "Input"
#define kParamInputSourceHint "What this channel of this tab reads: an input of the node, or the image of a buffer, that of the previous frame if the tab is this buffer or one before it. A comment \"// iChannel0: Buffer A, filter=nearest, wrap=clamp\" in the source of the tab sets it when a file or a preset is loaded, or by \"Auto. Params\". Without such a comment, a file or a preset sets the input that has the number of the channel, and \"Auto. Params\" changes nothing. Selecting an input of the node enables it. If two channels of a tab read the same image, they have the same filter and wrap mode, those of the last one."
#define kParamInputSourceOptionIChannel "iChannel"
#define kParamInputSourceOptionIChannelHint "The input of the node iChannel"

#define kParamInputName "inputName" // name for the label for each input

#define kParamInputEnable "inputEnable"
#define kParamInputEnableLabel "Enable"
#define kParamInputEnableHint "Enable this input."

#define kParamInputLabel "inputLabel"
#define kParamInputLabelLabel "Label"
#define kParamInputLabelHint "Label for this input in the user interface."

#define kParamInputHint "inputHint"
#define kParamInputHintLabel "Hint"
#define kParamInputHintHint "Help for this input."

#if defined(OFX_SUPPORTS_OPENGLRENDER) && defined(HAVE_OSMESA)
#define kParamEnableGPU "enableGPU"
#define kParamEnableGPULabel "Enable GPU Render"
#define kParamEnableGPUHint \
    "Enable GPU-based OpenGL render.\n" \
    "If the checkbox is checked but is not enabled (i.e. it cannot be unchecked), GPU render can not be enabled or disabled from the plugin and is probably part of the host options.\n" \
    "If the checkbox is not checked and is not enabled (i.e. it cannot be checked), GPU render is not available on this host."
#endif

#ifdef HAVE_OSMESA
#define kParamCPUDriver "cpuDriver"
#define kParamCPUDriverLabel "CPU Driver"
#define kParamCPUDriverHint "Driver for CPU rendering, among the Mesa drivers that this build of the plug-in includes."
#define kParamCPUDriverOptionSoftPipe "softpipe", "Gallium softpipe driver from Mesa. A single-threaded reference driver (slower, has GL_EXT_texture_filter_anisotropic GL_ARB_texture_query_lod GL_ARB_pipeline_statistics_query).", "softpipe"
#define kParamCPUDriverOptionLLVMPipe "llvmpipe", "Gallium llvmpipe driver from Mesa. Uses LLVM for JIT code generation and is multi-threaded (faster, has GL_ARB_buffer_storage GL_EXT_polygon_offset_clamp).", "llvmpipe"
#define kParamCPUDriverOptionSWR "swr", "OpenSWR driver from Mesa. Fully utilizes modern instruction sets like AVX and AVX2 to achieve high rendering performance.", "swr"
#define kParamCPUDriverDefault ShadertoyPlugin::eCPUDriverLLVMPipe // if available, else the first option
#if !defined(OFX_OSMESA_HAS_SOFTPIPE) && !defined(OFX_OSMESA_HAS_LLVMPIPE) && !defined(OFX_OSMESA_HAS_SWR)
#error "HAVE_OSMESA: define OFX_OSMESA_HAS_SOFTPIPE, OFX_OSMESA_HAS_LLVMPIPE or OFX_OSMESA_HAS_SWR (the Gallium drivers of OSMesa, which CMakeLists.txt finds)"
#endif
#endif

#define kParamRendererInfo "rendererInfo"
#define kParamRendererInfoLabel "Renderer Info..."
#define kParamRendererInfoHint "Retrieve information about the current OpenGL renderer."

#define kParamHelp "helpButton"
#define kParamHelpLabel "Help..."
#define kParamHelpHint "Display help about using Shadertoy."

#define kClipChannel "iChannel"


static std::vector<ShadertoyPlugin::Preset> gPresetsDefault;

static
bool
replace(string& str, const string& from, const string& to)
{
    size_t start_pos = str.find(from);
    if(start_pos == string::npos)
        return false;
    str.replace(start_pos, from.length(), to);
    return true;
}

static
string
unsignedToString(unsigned i)
{
    if (i == 0) {
        return "0";
    }
    string nb;
    for (unsigned j = i; j != 0; j /= 10) {
        nb = (char)( '0' + (j % 10) ) + nb;
    }

    return nb;
}

static
void
presetsFromDir(const string &dir, std::vector<ShadertoyPlugin::Preset>& presets)
{
    //std::printf( kOfxPluginPropFilePath"= %s", filePath.c_str() );
    char buf[1024];
    buf[sizeof(buf) - 1] = 0;
    presets.clear();
    std::set<string> filenames;
    FILE* fp = fopen( (dir + "/Shadertoy.txt").c_str(), "r" );
    if (fp != NULL) {
        //int i = 0;
        while (1) {
            if (std::fgets(buf, sizeof(buf) - 1, fp) == NULL) {
                break;
            }
            //++i;
            //printf("%3d: %s", i, line);
            if (buf[0] == '#') { // skip comments
                continue;
            }
            // a line looks like
            //    {"Ball",                            "ball.frag.glsl",                 99,-1,-1,-1},
            const char* desc = std::strchr(buf, '"');
            if (desc == NULL) {
                continue;
            }
            ++desc;
            const char* desc_end = std::strchr(desc, '"');
            if (desc_end == NULL) {
                continue;
            }
            string description(desc, desc_end);
            ++desc_end;
            const char* file = std::strchr(desc_end, '"');
            if (file == NULL) {
                continue;
            }
            ++file;
            const char* file_end = std::strchr(file, '"');
            if (file_end == NULL) {
                continue;
            }
            string filename = dir + '/' + string(file, file_end);
            //printf("%s,%s\n", description.c_str(), filename.c_str());
            // check if file is readable
            FILE* fps = std::fopen( filename.c_str(), "r" );
            if (fps == NULL) {
                //printf("%s cannot open\n", filename.c_str());
                continue;
            }
            std::fclose(fps);
            // make sure there is no preset with the same filename
            // fixes https://github.com/MrKepzie/Natron/issues/1724
            if ( filenames.find(filename) == filenames.end() ) {
                presets.push_back( ShadertoyPlugin::Preset(description, filename) );
            }
            filenames.insert(filename);
        }
        std::fclose(fp);
    }
}

// The name of a param of a tab other than Image: "bufferASource", "bufferAInput0"...
static
string
tabParamName(int tab,
             const string& name)
{
    assert(0 <= tab && tab < NBBUFFERS);

    return string("buffer") + (char)('A' + tab) + name;
}

static
string
sourceParamName(int tab)
{
    return (tab == eTabImage) ? string(kParamImageShaderSource) : (tab == eTabCommon) ? string(kParamCommonSource) : tabParamName(tab, "Source");
}

// The name of a param of a channel: name is kParamInputSource, kParamInputFilter or kParamInputWrap, the one of Image
static
string
channelParamName(int tab,
                 const char* name,
                 unsigned channel)
{
    const string nb = unsignedToString(channel);
    if (tab == eTabImage) {
        return name + nb;
    }

    return tabParamName( tab, ( !std::strcmp(name, kParamInputSource) ? "Input" : !std::strcmp(name, kParamInputFilter) ? "Filter" : "Wrap" ) + nb );
}

double
ShadertoyPlugin::ftod(float f)
{
    double      d, exponent, mantissa, power10;
    bool        bNegative;

#ifdef FTOD_10_TO_6TH
#undef FTOD_10_TO_6TH
#endif
#ifdef FTOD_10_TO_7TH
#undef FTOD_10_TO_7TH
#endif
#define FTOD_10_TO_6TH  ((double) 1000000.0)
#define FTOD_10_TO_7TH  ((double)10000000.0)

    d = (double)f;
    if (d == (double)0.0) {
        return d;
    }
    if (d < (double)0.0) {
        d = -d;
        bNegative = true;
    } else {
        bNegative = false;
    }

    exponent = std::floor(std::log10(d) + (double)0.00005);
    power10 = std::pow( (double)10.0, exponent );
    mantissa = d / power10;
    if (mantissa < (double)1.0) {
        d = (floor((mantissa*FTOD_10_TO_7TH)+0.5)/FTOD_10_TO_7TH) * power10;
    } else {
        d = (floor((mantissa*FTOD_10_TO_6TH)+ 0.5)/FTOD_10_TO_6TH) * power10;
    }
    return (bNegative ? -d : d);
}

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */

ShadertoyPlugin::ShadertoyPlugin(OfxImageEffectHandle handle)
    : ImageEffect(handle)
    , _dstClip(NULL)
    , _srcClips(NBINPUTS, (Clip*)        NULL)
    , _inputEnable  (NBINPUTS, (BooleanParam*) NULL)
    , _inputLabel   (NBINPUTS, (StringParam*) NULL)
    , _inputHint    (NBINPUTS, (StringParam*) NULL)
    , _channelInput()
    , _channelFilter()
    , _channelWrap()
    , _bbox(NULL)
    , _format(NULL)
    , _formatSize(NULL)
    , _formatPar(NULL)
    , _imageShaderFileName(NULL)
    , _imageShaderPresetDir(NULL)
    , _imageShaderPreset(NULL)
    , _imageShaderPresetString(NULL)
    , _shaderLanguage(NULL)
    , _sources()
    , _imageShaderCompile(NULL)
    , _startFrame(NULL)
    , _maxReplay(NULL)
    , _resetBuffers(NULL)
    , _imageShaderTriggerRender(NULL)
    , _imageShaderParamsUpdated(NULL)
    , _mouseParams(NULL)
    , _mousePosition(NULL)
    , _mouseClick(NULL)
    , _mousePressed(NULL)
    , _date(NULL)
    , _groupExtra(NULL)
    , _paramCount(NULL)
    , _paramGroup     (NBUNIFORMS, (GroupParam*)   NULL)
    , _paramType      (NBUNIFORMS, (ChoiceParam*)  NULL)
    , _paramName      (NBUNIFORMS, (StringParam*)  NULL)
    , _paramLabel     (NBUNIFORMS, (StringParam*)  NULL)
    , _paramHint      (NBUNIFORMS, (StringParam*)  NULL)
    , _paramValueBool (NBUNIFORMS, (BooleanParam*) NULL)
    , _paramValueInt  (NBUNIFORMS, (IntParam*)     NULL)
    , _paramValueFloat(NBUNIFORMS, (DoubleParam*)  NULL)
    , _paramValueVec2 (NBUNIFORMS, (Double2DParam*)     NULL)
    , _paramValueVec3 (NBUNIFORMS, (RGBParam*)NULL)
    , _paramValueVec4 (NBUNIFORMS, (RGBAParam*)    NULL)
    , _paramDefaultBool (NBUNIFORMS, (BooleanParam*) NULL)
    , _paramDefaultInt  (NBUNIFORMS, (IntParam*)     NULL)
    , _paramDefaultFloat(NBUNIFORMS, (DoubleParam*)  NULL)
    , _paramDefaultVec2 (NBUNIFORMS, (Double2DParam*)     NULL)
    , _paramDefaultVec3 (NBUNIFORMS, (RGBParam*)NULL)
    , _paramDefaultVec4 (NBUNIFORMS, (RGBAParam*)    NULL)
    , _paramMinInt  (NBUNIFORMS, (IntParam*)     NULL)
    , _paramMinFloat(NBUNIFORMS, (DoubleParam*)  NULL)
    , _paramMinVec2 (NBUNIFORMS, (Double2DParam*)     NULL)
    , _paramMaxInt  (NBUNIFORMS, (IntParam*)     NULL)
    , _paramMaxFloat(NBUNIFORMS, (DoubleParam*)  NULL)
    , _paramMaxVec2 (NBUNIFORMS, (Double2DParam*)     NULL)
    , _enableGPU(NULL)
    , _cpuDriver(NULL)
    , _imageShaderID(1)
    , _imageShaderUniformsID(1)
    , _imageShaderUpdateParams(false)
    , _imageShaderParams()
    , _imageShaderCompiled(false)
    , _openGLContextData()
    , _rendererInfoPath(0)
    , _feedback(0)
    , _feedbackResets(0)
    , _sequence(0)
    , _inSequence(false)
    , _renderFailed(false)
    , _presets(gPresetsDefault)
{
    _dstClip = fetchClip(kOfxImageEffectOutputClipName);
    assert( _dstClip && (!_dstClip->isConnected() || _dstClip->getPixelComponents() == ePixelComponentRGBA ||
                         _dstClip->getPixelComponents() == ePixelComponentAlpha) );
    switch ( getContext() ) {
    case eContextFilter:
        _srcClips[0] = fetchClip(kOfxImageEffectSimpleSourceClipName);
        for (unsigned j = 1; j < NBINPUTS; ++j) {
            _srcClips[j] = fetchClip( string(kClipChannel) + unsignedToString(j) );
        }
        break;
    case eContextGenerator:
    case eContextGeneral:
    default:
        for (unsigned j = 0; j < NBINPUTS; ++j) {
            _srcClips[j] = fetchClip( string(kClipChannel) + unsignedToString(j) );
        }
        break;
    }
    for (unsigned i = 0; i < NBINPUTS; ++i) {
        assert( (!_srcClips[i] && getContext() == eContextGenerator) ||
                ( _srcClips[i] && (!_srcClips[i]->isConnected() ||
                                   _srcClips[i]->getPixelComponents() == ePixelComponentRGBA ||
                                   _srcClips[i]->getPixelComponents() == ePixelComponentAlpha) ) );
        string nb = unsignedToString(i);
        _inputEnable[i] = fetchBooleanParam(kParamInputEnable + nb);
        _inputLabel[i] = fetchStringParam(kParamInputLabel + nb);
        _inputHint[i] = fetchStringParam(kParamInputHint + nb);
        for (int tab = 0; tab < NBTABS; ++tab) {
            _channelInput[tab][i] = fetchChoiceParam( channelParamName(tab, kParamInputSource, i) );
            _channelFilter[tab][i] = fetchChoiceParam( channelParamName(tab, kParamInputFilter, i) );
            _channelWrap[tab][i] = fetchChoiceParam( channelParamName(tab, kParamInputWrap, i) );
        }
        assert(_inputEnable[i] && _inputLabel[i] && _inputHint[i]);
    }

    _bbox = fetchChoiceParam(kParamBBox);
    _format = fetchChoiceParam(kParamFormat);
    _formatSize = fetchInt2DParam(kParamFormatSize);
    _formatPar = fetchDoubleParam(kParamFormatPAR);
    assert(_bbox && _format && _formatSize && _formatPar);
    _imageShaderFileName = fetchStringParam(kParamImageShaderFileName);
    if ( paramExists(kParamImageShaderPresetDir) ) {
        _imageShaderPresetDir = fetchStringParam(kParamImageShaderPresetDir);
        _imageShaderPreset = fetchChoiceParam(kParamImageShaderPreset);
        _imageShaderPresetString = fetchStringParam(kNatronOfxParamStringSublabelName);
    }
    _shaderLanguage = fetchChoiceParam(kParamShaderLanguage);
    for (int tab = 0; tab <= eTabCommon; ++tab) {
        _sources[tab] = fetchStringParam( sourceParamName(tab) );
    }
    _imageShaderCompile = fetchPushButtonParam(kParamImageShaderCompile);
    _startFrame = fetchIntParam(kParamStartFrame);
    _maxReplay = fetchIntParam(kParamMaxReplay);
    _resetBuffers = fetchPushButtonParam(kParamResetBuffers);
    _imageShaderTriggerRender = fetchIntParam(kParamImageShaderTriggerRender);
    _imageShaderParamsUpdated = fetchBooleanParam(kParamImageShaderParamsUpdated);
    assert(_imageShaderFileName && _shaderLanguage && _imageShaderCompile && _imageShaderTriggerRender && _imageShaderParamsUpdated);
    _mouseParams = fetchBooleanParam(kParamMouseParams);
    assert(_mouseParams);
    _mousePosition = fetchDouble2DParam(kParamMousePosition);
    _mouseClick = fetchDouble2DParam(kParamMouseClick);
    _mousePressed = fetchBooleanParam(kParamMousePressed);
    assert(_mousePosition && _mousePressed && _mouseClick);
    _date = fetchRGBAParam(kParamDate);
    assert(_date);
    _groupExtra = fetchGroupParam(kGroupExtraParameters);
    _paramCount = fetchIntParam(kParamCount);
    assert(_groupExtra && _paramCount);
    const ImageEffectHostDescription &hostDescription = *getImageEffectHostDescription();
    const unsigned int nbuniforms = (hostDescription.hostName == "uk.co.thefoundry.nuke" && hostDescription.versionMajor == 7) ? SHADERTOY_NBUNIFORMS_NUKE7 : NBUNIFORMS; //if more than 7, Nuke 7's parameter page goes blank when unfolding the Extra Parameters group
    _paramGroup.resize(nbuniforms);
    _paramType.resize(nbuniforms);
    _paramName.resize(nbuniforms);
    _paramLabel.resize(nbuniforms);
    _paramHint.resize(nbuniforms);
    _paramValueBool.resize(nbuniforms);
    _paramValueInt.resize(nbuniforms);
    _paramValueFloat.resize(nbuniforms);
    _paramValueVec2.resize(nbuniforms);
    _paramValueVec3.resize(nbuniforms);
    _paramValueVec4.resize(nbuniforms);
    _paramDefaultBool.resize(nbuniforms);
    _paramDefaultInt.resize(nbuniforms);
    _paramDefaultFloat.resize(nbuniforms);
    _paramDefaultVec2.resize(nbuniforms);
    _paramDefaultVec3.resize(nbuniforms);
    _paramDefaultVec4.resize(nbuniforms);
    _paramMinInt.resize(nbuniforms);
    _paramMinFloat.resize(nbuniforms);
    _paramMinVec2.resize(nbuniforms);
    _paramMaxInt.resize(nbuniforms);
    _paramMaxFloat.resize(nbuniforms);
    _paramMaxVec2.resize(nbuniforms);
    for (unsigned i = 0; i < nbuniforms; ++i) {
        // generate the number string
        string nb = unsignedToString(i);
        _paramGroup[i]      = fetchGroupParam   (kGroupParameter  + nb);
        _paramType[i]       = fetchChoiceParam  (kParamType       + nb);
        _paramName[i]       = fetchStringParam  (kParamName       + nb);
        _paramLabel[i]      = fetchStringParam  (kParamLabel      + nb);
        _paramHint[i]       = fetchStringParam  (kParamHint       + nb);
        _paramValueBool[i]  = fetchBooleanParam (kParamValueBool  + nb);
        _paramValueInt[i]   = fetchIntParam     (kParamValueInt   + nb);
        _paramValueFloat[i] = fetchDoubleParam  (kParamValueFloat + nb);
        _paramValueVec2[i]  = fetchDouble2DParam(kParamValueVec2  + nb);
        _paramValueVec3[i]  = fetchRGBParam     (kParamValueVec3  + nb);
        _paramValueVec4[i]  = fetchRGBAParam    (kParamValueVec4  + nb);
        _paramDefaultBool[i]  = fetchBooleanParam (kParamDefaultBool  + nb);
        _paramDefaultInt[i]   = fetchIntParam     (kParamDefaultInt   + nb);
        _paramDefaultFloat[i] = fetchDoubleParam  (kParamDefaultFloat + nb);
        _paramDefaultVec2[i]  = fetchDouble2DParam(kParamDefaultVec2  + nb);
        _paramDefaultVec3[i]  = fetchRGBParam(kParamDefaultVec3  + nb);
        _paramDefaultVec4[i]  = fetchRGBAParam    (kParamDefaultVec4  + nb);
        _paramMinInt[i]   = fetchIntParam     (kParamMinInt   + nb);
        _paramMinFloat[i] = fetchDoubleParam  (kParamMinFloat + nb);
        _paramMinVec2[i]  = fetchDouble2DParam(kParamMinVec2  + nb);
        _paramMaxInt[i]   = fetchIntParam     (kParamMaxInt   + nb);
        _paramMaxFloat[i] = fetchDoubleParam  (kParamMaxFloat + nb);
        _paramMaxVec2[i]  = fetchDouble2DParam(kParamMaxVec2  + nb);
        assert(_paramGroup[i] && _paramType[i] && _paramName[i] && _paramLabel[i] && _paramHint[i] && _paramValueBool[i] && _paramValueInt[i] && _paramValueFloat[i] && _paramValueVec2[i] && _paramValueVec3[i] && _paramValueVec4[i]);
    }
#if defined(OFX_SUPPORTS_OPENGLRENDER) && defined(HAVE_OSMESA)
    _enableGPU = fetchBooleanParam(kParamEnableGPU);
    assert(_enableGPU);
    if (!hostDescription.supportsOpenGLRender) {
        _enableGPU->setEnabled(false);
    }
    setSupportsOpenGLRender( _enableGPU->getValue() );
#endif

    initOpenGL();
#if defined(HAVE_OSMESA)
    if ( OSMesaDriverSelectable() ) {
        _cpuDriver = fetchChoiceParam(kParamCPUDriver);
    }
    initMesa();
#endif
    _imageShaderCompile->setEnabled(false); // always compile on first render

    // Trigger a render, so that the shader is compiled and parameters are updated.
    // OpenFX allows this, see http://openfx.sourceforge.net/Documentation/1.4/ofxProgrammingReference.html#SettingParams
    // ... but also forbids this, see http://openfx.sourceforge.net/Documentation/1.4/ofxProgrammingReference.html#OfxParameterSuiteV1_paramSetValue
    // TODO: only do if necessary
    _imageShaderTriggerRender->setValue(_imageShaderTriggerRender->getValue() + 1);

    // finally, update the GUI
    syncPrivateData();
}

void
ShadertoyPlugin::syncPrivateData()
{
    updateExtra();
    updateVisibility();
    updateClips();
}

ShadertoyPlugin::~ShadertoyPlugin()
{
    exitOpenGL();
#if defined(HAVE_OSMESA)
    exitMesa();
#endif
}

////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */

////////////////////////////////////////////////////////////////////////////////
// basic plugin render function, just a skelington to instantiate templates from

// the overridden render function
void
ShadertoyPlugin::render(const RenderArguments &args)
{
    if ( !kSupportsRenderScale && ( (args.renderScale.x != 1.) || (args.renderScale.y != 1.) ) ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    for (unsigned i = 0; i < NBINPUTS; ++i) {
        assert( kSupportsMultipleClipPARs   || !_srcClips[i] || !_srcClips[i]->isConnected() || _srcClips[i]->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
        assert( kSupportsMultipleClipDepths || !_srcClips[i] || !_srcClips[i]->isConnected() || _srcClips[i]->getPixelDepth()       == _dstClip->getPixelDepth() );
    }

    bool openGLRender = false;
#if defined(OFX_SUPPORTS_OPENGLRENDER)
    openGLRender = args.openGLEnabled;

    const bool isResolve = getImageEffectHostDescription()->hostName.compare(0, 14, "DaVinciResolve") == 0;
    if (isResolve) {
        // DaVinci Resolve (at least 19) does not advertise OpenGL render support in its host
        // description, and always executes the standard (CPU) render (issue #69).
        // On the Edit/Color pages, an OpenGL context is current when render is called,
        // thus we can do off-screen rendering.
        // We execute the OpenGL code, but with args.openGLEnabled = false, which creates a
        // framebuffer and reads back the rendered image using glReadPixels.
        // The Fusion page renders from its own threads without a current context, and GL
        // calls then crash Resolve (issue #69): use OSMesa there, if available.
        // The same if the current context can't run this Shader Language.
        std::string error;
        openGLRender = (createOpenGLContext( (ShaderLanguageEnum)_shaderLanguage->getValue(), error ) != nullptr);
#ifndef HAVE_OSMESA
        // Defensive: without OSMesa, describe() refuses the plugin on hosts that don't advertise
        // OpenGL render support, so this only matters if a Resolve version advertises it.
        if (!openGLRender) {
            setPersistentMessage(Message::eMessageError, "", "No OpenGL context is available for rendering (e.g. on the DaVinci Resolve Fusion page): " + error + ". "
                                 "Use a Shadertoy plugin built with OSMesa CPU rendering.");
        }
#endif
    }

    {
        // _rendererInfo is filled by whichever path renders first: refill it when the path
        // changes (on Resolve, GL on the Edit/Color pages, OSMesa on the Fusion page; on macOS,
        // WebGL 2 shaders are rendered in another OpenGL context)
        const int path = (openGLRender ? 0 : 1) + ( (_shaderLanguage->getValue() == eShaderLanguageWebGL2) ? 2 : 0 );
        std::lock_guard<std::mutex> lock(_rendererInfoMutex);
        if (_rendererInfoPath != path) {
            _rendererInfo.clear();
            _rendererInfoPath = path;
        }
    }

    // do the rendering
    if (openGLRender) {
        renderGL(args);
#ifndef HAVE_OSMESA
        if (isResolve) {
            clearPersistentMessage(); // the "No OpenGL context" error above, if a previous render set it
        }
#endif

        return;
    }
#endif
#ifdef HAVE_OSMESA
    if (!openGLRender) {
        return renderMesa(args);
    }
#endif // HAVE_OSMESA
    throwSuiteStatusException(kOfxStatFailed);
}

void
ShadertoyPlugin::beginSequenceRender(const BeginSequenceRenderArguments &args)
{
    ++_sequence;
    _inSequence = !args.isInteractive;
}

void
ShadertoyPlugin::endSequenceRender(const EndSequenceRenderArguments &/*args*/)
{
    ++_sequence;
    _inSequence = false;
}

// Don't use the images that were kept for the next frame any more, and free those that can be freed now: in OpenGL, the next
// render frees them, in their context.
void
ShadertoyPlugin::freeFeedback()
{
    ++_feedbackResets;
#ifdef HAVE_OSMESA
    exitMesa(); // (those that are not rendering)
#endif
}

void
ShadertoyPlugin::purgeCaches()
{
    freeFeedback();
}

// The earlier frames of this input that a render at this time may read, if a buffer of a shader with feedback reads it. A
// render that needs more of them than Max Replay fails.
bool
ShadertoyPlugin::getFeedbackRange(double time,
                                  unsigned input,
                                  OfxRangeD& range) const
{
    const unsigned int feedback = _feedback;
    const double first = _startFrame->getValue();
    if ( !(feedback & kFeedback) || !( feedback & (1u << input) ) || (time < first) ) {
        return false;
    }
    range.max = std::floor(time);
    range.min = (std::max)( first, range.max - _maxReplay->getValue() );

    return true;
}

// The region of definition of a connected input, empty if the host can't tell it
OfxRectD
ShadertoyPlugin::clipRegion(unsigned input,
                            double time) const
{
    try {
        return _srcClips[input]->getRegionOfDefinition(time);
    } catch (const OFX::Exception::Suite&) {
        return OfxRectD{0., 0., 0., 0.};
    }
}

void
ShadertoyPlugin::getFramesNeeded(const FramesNeededArguments &args,
                                 FramesNeededSetter &frames)
{
    for (unsigned i = 0; i < NBINPUTS; ++i) {
        OfxRangeD range;
        if ( _srcClips[i] && _srcClips[i]->isConnected() && _inputEnable[i]->getValue() && getFeedbackRange(args.time, i, range) ) {
            frames.setFramesNeeded(*_srcClips[i], range);
            if (args.time > range.max) { // between two frames: for Image
                range.min = range.max = args.time;
                frames.setFramesNeeded(*_srcClips[i], range);
            }
        }
    }
}

// The OFX spec only calls kOfxImageEffectActionGetTimeDomain in the general context, where the iChannels are all
// optional (its default would be infinite): the spec's rule applied to the connected inputs, their union
bool
ShadertoyPlugin::getTimeDomain(OfxRangeD &range)
{
    if (getContext() != eContextGeneral) {
        return false;
    }

    return ofxsTimeDomainUnionOfConnectedClips(_srcClips.begin(), _srcClips.end(), range);
}

// overriding getRegionOfDefinition is necessary to tell the host that we do not support render scale
bool
ShadertoyPlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                       OfxRectD &rod)
{
    if ( !kSupportsRenderScale && ( (args.renderScale.x != 1.) || (args.renderScale.y != 1.) ) ) {
        throwSuiteStatusException(kOfxStatFailed);
    }

    const double time = args.time;
    int bboxChoice = _bbox->getValueAtTime(time);
    if (bboxChoice == eBBoxDefault) {
        // use the default RoD
        return false;
    }
    if (bboxChoice == eBBoxFormat) {
        int w, h;
        _formatSize->getValueAtTime(time, w, h);
        const OfxRectI pixelFormat = {0, 0, w, h};
        // a PAR that is not > 0 is 1, as in getClipPreferences()
        rod = Coords::formatToCanonical( pixelFormat, _formatPar->getValueAtTime(time) );

        return true;
    }
    /*if (bboxChoice == eBBoxSize) {
        _size->getValueAtTime(time, rod.x2, rod.y2);
        _btmLeft->getValueAtTime(time, rod.x1, rod.y1);
        rod.x2 += rod.x1;
        rod.y2 += rod.y1;

        return true;
       }*/

    bool inputEnable[NBINPUTS];
    for (unsigned i = 0; i < NBINPUTS; ++i) {
        inputEnable[i] = _inputEnable[i]->getValue();
    }

    if (bboxChoice >= eBBoxIChannel) {
        unsigned i = bboxChoice - eBBoxIChannel;
        // i may be out of range if the parameter was set from an invalid BBox comment
        if ( (i < NBINPUTS) && inputEnable[i] && _srcClips[i] && _srcClips[i]->isConnected() ) {
            rod = _srcClips[i]->getRegionOfDefinition(time);

            return true;
        }

        // use the default RoD
        return false;
    }

    std::vector<OfxRectD> rods;
    for (unsigned i = 0; i < NBINPUTS; ++i) {
        if ( inputEnable[i] && _srcClips[i] && _srcClips[i]->isConnected() ) {
            rods.push_back( _srcClips[i]->getRegionOfDefinition(time) );
        }
    }
    if (rods.size() == 0) {
        return false;
    }
    rod = rods[0];
    if (bboxChoice == eBBoxUnion) { //union
        for (unsigned i = 1; i < rods.size(); ++i) {
            Coords::rectBoundingBox(rod, rods[i], &rod);
        }
    } else {  //intersection
        for (unsigned i = 1; i < rods.size(); ++i) {
            Coords::rectIntersection(rod, rods[i], &rod);
        }
        // may return an empty RoD if intersection is empty
    }

    return true;
} // ShadertoyPlugin::getRegionOfDefinition

void
ShadertoyPlugin::getRegionsOfInterest(const RegionsOfInterestArguments &args,
                                      RegionOfInterestSetter &rois)
{
    if ( !kSupportsRenderScale && ( (args.renderScale.x != 1.) || (args.renderScale.y != 1.) ) ) {
        throwSuiteStatusException(kOfxStatFailed);

        return;
    }

    bool inputEnable[NBINPUTS];
    for (unsigned i = 0; i < NBINPUTS; ++i) {
        inputEnable[i] = _inputEnable[i]->getValue();
    }

    // The effect requires full images to render any region
    for (unsigned i = 0; i < NBINPUTS; ++i) {
        OfxRectD srcRoI;

        if ( inputEnable[i] && _srcClips[i] && _srcClips[i]->isConnected() ) {
            srcRoI = _srcClips[i]->getRegionOfDefinition(args.time);
            // The host may crop the image of any frame to this region, and a clip has only one for a render: that of all the
            // frames that it may read
            OfxRangeD range;
            if ( getFeedbackRange(args.time, i, range) ) {
                for (double t = range.min; t <= range.max; ++t) {
                    Coords::rectBoundingBox(srcRoI, clipRegion(i, t), &srcRoI);
                }
            }
            rois.setRegionOfInterest(*_srcClips[i], srcRoI);
        }
    }
}

void
ShadertoyPlugin::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
    // The Output has the components of iChannel0, mapped to the ones that Output supports (RGBA and Alpha).
    // Only in the general context: in the filter context, the plug-in "cannot change the component type of the
    // Output clip, it will always be the same as the Source clip", and in the generator context it "cannot
    // change the component type of the Output clip" (ofxImageEffectContexts.rst).
    if ( _srcClips[0] && (getContext() == eContextGeneral) ) {
        const PixelComponentEnum srcComps = _srcClips[0]->getUnmappedPixelComponents();
        if (srcComps == ePixelComponentAlpha) {
            clipPreferences.setClipComponents(*_dstClip, ePixelComponentAlpha);
        } else if (srcComps != ePixelComponentNone) {
            // RGBA, or RGB (and others) mapped to RGBA: Output does not support RGB
            clipPreferences.setClipComponents(*_dstClip, ePixelComponentRGBA);
            if (srcComps == ePixelComponentRGB) {
                // an RGB image is opaque (Natron also made the RGBA output opaque for the RGB request)
                clipPreferences.setOutputPremultiplication(eImageOpaque);
            }
        }
    }
    clipPreferences.setOutputFrameVarying(true);
    clipPreferences.setOutputHasContinuousSamples(true);
    BBoxEnum bbox = (BBoxEnum)_bbox->getValue();
    if (bbox == eBBoxFormat) {
        // Shadertoy does not support multiple clip PARs (its uniforms mix the pixels of the inputs), so it
        // may not set the output PAR: "If the plugin sets this to 0, then the host will transparently map
        // all of an effect's input and output clips to a single pixel aspect ratio" (ofxClipPreferences.rst).
        // The Format keeps its canonical size (getRegionOfDefinition()), in pixels of the output PAR: that
        // of the first connected input, else the project's
        int w, h;
        _formatSize->getValue(w, h);
        double outputPar = getProjectPixelAspectRatio();
        for (unsigned i = 0; i < NBINPUTS; ++i) {
            if ( _srcClips[i] && _srcClips[i]->isConnected() ) {
                outputPar = _srcClips[i]->getPixelAspectRatio();
                break;
            }
        }
        outputPar = Coords::parOrOne(outputPar);
        const OfxRectI format = {0, 0, w, h};
        const OfxRectD rod = Coords::formatToCanonical( format, _formatPar->getValue() );
        const OfxPointD rsOne = {1., 1.};
        OfxRectI pixelFormat;
        Coords::toPixelNearest(rod, rsOne, outputPar, &pixelFormat);
        clipPreferences.setOutputFormat(pixelFormat);
    }
}

static inline
bool
starts_with(const string &str,
            const string &prefix)
{
    return (str.substr( 0, prefix.size() ) == prefix);
}

// Set a choice, if it changes: setting it to the same value may trigger an unnecessary instancechanged on some hosts
static
void
setChoice(ChoiceParam* param,
          int value)
{
    if (param->getValue() != value) {
        param->setValue(value);
    }
}

static
void
setString(StringParam* param,
          const string& value)
{
    string previous;
    param->getValue(previous);
    if (previous != value) {
        param->setValue(value);
    }
}

void
ShadertoyPlugin::updateVisibility()
{
    BBoxEnum bbox = (BBoxEnum)_bbox->getValue();
    bool hasFormat = (bbox == eBBoxFormat);

    //bool hasSize = (bbox == eBBoxSize);

    _format->setIsSecretAndDisabled(!hasFormat);
    //_size->setIsSecretAndDisabled(!hasSize);
    //_recenter->setIsSecretAndDisabled(!hasSize);
    //_btmLeft->setIsSecretAndDisabled(!hasSize);

    bool mouseParams = _mouseParams->getValue();
    _mousePosition->setIsSecretAndDisabled(!mouseParams);
    _mouseClick->setIsSecretAndDisabled(!mouseParams);
    _mousePressed->setIsSecretAndDisabled(!mouseParams);

    unsigned paramCount = (std::max)( 0, (std::min)(_paramCount->getValue(), (int)_paramType.size()) );
    for (unsigned i = 0; i < _paramType.size(); ++i) {
        updateVisibilityParam(i, i < paramCount);
    }
    ShaderSources sources;
    getSources(sources);
    bool hasBuffers = false;
    for (int tab = 0; tab < NBBUFFERS; ++tab) {
        const bool exists = !isBlank(sources[tab]);
        hasBuffers = hasBuffers || exists;
        for (unsigned i = 0; i < NBINPUTS; ++i) {
            const bool visible = exists && usesChannel(sources, tab, i);
            _channelInput[tab][i]->setIsSecretAndDisabled(!visible);
            _channelFilter[tab][i]->setIsSecretAndDisabled(!visible);
            _channelWrap[tab][i]->setIsSecretAndDisabled(!visible);
        }
    }
    updateFeedback(sources);
    for (unsigned i = 0; i < NBINPUTS; ++i) {
        bool enabled = _inputEnable[i]->getValue();
        //_srcClips[i]->setIsSecretAndDisabled(!enabled);
        _inputLabel[i]->setIsSecretAndDisabled(!enabled);
        _inputHint[i]->setIsSecretAndDisabled(!enabled);
        // (this channel of Image may read a buffer, and not this input)
        const bool visible = enabled || ( hasBuffers && usesChannel(sources, eTabImage, i) );
        _channelInput[eTabImage][i]->setIsSecretAndDisabled( !(visible && hasBuffers) );
        _channelFilter[eTabImage][i]->setIsSecretAndDisabled(!visible);
        _channelWrap[eTabImage][i]->setIsSecretAndDisabled(!visible);
    }
}

// Does a buffer read the image of the previous frame, and then which inputs of the node do the buffers read?
void
ShadertoyPlugin::updateFeedback(const ShaderSources& sources)
{
    int reads[NBTABS][NBINPUTS];
    for (int tab = 0; tab < NBTABS; ++tab) {
        for (unsigned i = 0; i < NBINPUTS; ++i) {
            const int input = _channelInput[tab][i]->getValue();
            const int buffer = input - NBINPUTS;
            const bool exists = (buffer < 0) || ( (buffer < NBBUFFERS) && !isBlank(sources[buffer]) );
            reads[tab][i] = ( exists && usesChannel(sources, tab, i) ) ? input : -1;
        }
    }
    const TabGraph graph = getTabGraph(reads);
    unsigned int feedback = 0;
    if (graph.hasFeedback) {
        feedback = kFeedback;
        for (int tab = 0; tab < NBBUFFERS; ++tab) {
            for (int input : reads[tab]) {
                if ( graph.used[tab] && (0 <= input) && (input < NBINPUTS) ) {
                    feedback |= 1u << input;
                }
            }
        }
    }
    _feedback = feedback;
    _startFrame->setIsSecretAndDisabled(!graph.hasFeedback);
    _maxReplay->setIsSecretAndDisabled(!graph.hasFeedback);
    _resetBuffers->setIsSecretAndDisabled(!graph.hasFeedback);
    // The image of a frame is the same in any order, so this is for speed: 2, "it is best to render sequentially, but will
    // still produce correct results if not" (kOfxImageEffectInstancePropSequentialRender, ofxImageEffect.h). Natron 2.6
    // follows 2 only on the node that it renders, and 1 also on the nodes before it. If a buffer reads an input, each of
    // its renders computes all the frames (see render()): in order, they would only wait for each other.
    const bool readsInputs = (feedback & ~kFeedback) != 0;
    setSequentialRender( !graph.hasFeedback ? eSequentialRenderNo :
                         (getImageEffectHostDescription()->isNatron && !readsInputs) ? eSequentialRenderYes : eSequentialRenderIfPossible );
}

void
ShadertoyPlugin::updateClips()
{
    for (unsigned i = 0; i < NBINPUTS; ++i) {
        bool enabled = _inputEnable[i]->getValue();
        _srcClips[i]->setIsSecret(!enabled);
        string s;
        _inputLabel[i]->getValue(s);
        if ( s.empty() ) {
            string iChannelX(kClipChannel);
            iChannelX += unsignedToString(i);
            _srcClips[i]->setLabel(iChannelX);
        } else {
            _srcClips[i]->setLabel(s);
        }
        _inputHint[i]->getValue(s);
        _srcClips[i]->setHint(s);
    }
}

void
ShadertoyPlugin::updateVisibilityParam(unsigned i,
                                       bool visible)
{
    UniformTypeEnum paramType = (UniformTypeEnum)_paramType[i]->getValue();
    bool isBool = false;
    bool isInt = false;
    bool isFloat = false;
    bool isVec2 = false;
    bool isVec3 = false;
    bool isVec4 = false;

    string name;
    _paramName[i]->getValue(name);
    if ( visible && !name.empty() ) {
        switch (paramType) {
        case eUniformTypeNone: {
            break;
        }
        case eUniformTypeBool: {
            isBool = true;
            break;
        }
        case eUniformTypeInt: {
            isInt = true;
            break;
        }
        case eUniformTypeFloat: {
            isFloat = true;
            break;
        }
        case eUniformTypeVec2: {
            isVec2 = true;
            break;
        }
        case eUniformTypeVec3: {
            isVec3 = true;
            break;
        }
        case eUniformTypeVec4: {
            isVec4 = true;
            break;
        }
        default: {
            break;
        }
        }
    }

    // close the group if it becomes invisible
    if (!visible) {
        _paramGroup[i]->setOpen(false);
    }
    _paramGroup[i]->setIsSecretAndDisabled(!visible);
    _paramType[i]->setIsSecretAndDisabled(!visible);
    _paramName[i]->setIsSecretAndDisabled(!visible);
    _paramLabel[i]->setIsSecretAndDisabled( !visible || name.empty() );
    _paramHint[i]->setIsSecretAndDisabled( !visible || name.empty() );
    _paramValueBool[i]->setIsSecretAndDisabled(!isBool);
    _paramValueInt[i]->setIsSecretAndDisabled(!isInt);
    _paramValueFloat[i]->setIsSecretAndDisabled(!isFloat);
    _paramValueVec2[i]->setIsSecretAndDisabled(!isVec2);
    _paramValueVec3[i]->setIsSecretAndDisabled(!isVec3);
    _paramValueVec4[i]->setIsSecretAndDisabled(!isVec4);
    _paramDefaultBool[i]->setIsSecretAndDisabled(!isBool);
    _paramDefaultInt[i]->setIsSecretAndDisabled(!isInt);
    _paramDefaultFloat[i]->setIsSecretAndDisabled(!isFloat);
    _paramDefaultVec2[i]->setIsSecretAndDisabled(!isVec2);
    _paramDefaultVec3[i]->setIsSecretAndDisabled(!isVec3);
    _paramDefaultVec4[i]->setIsSecretAndDisabled(!isVec4);
    _paramMinInt[i]->setIsSecretAndDisabled(!isInt);
    _paramMinFloat[i]->setIsSecretAndDisabled(!isFloat);
    _paramMinVec2[i]->setIsSecretAndDisabled(!isVec2);
    //_paramMinVec3[i]->setIsSecretAndDisabled(!isVec3);
    //_paramMinVec4[i]->setIsSecretAndDisabled(!isVec4);
    _paramMaxInt[i]->setIsSecretAndDisabled(!isInt);
    _paramMaxFloat[i]->setIsSecretAndDisabled(!isFloat);
    _paramMaxVec2[i]->setIsSecretAndDisabled(!isVec2);
    //_paramMaxVec3[i]->setIsSecretAndDisabled(!isVec3);
    //_paramMaxVec4[i]->setIsSecretAndDisabled(!isVec4);
} // ShadertoyPlugin::updateVisibilityParam

// for each extra parameter that has a nonempty name and a type, set the label of its Value param to its name.
// If the label is not the default label, then it was set by the host before plugin creation, and we can assume it comes from a loaded project and there was a previous shader compilation => no need to trigger a render, and we can hide the number of params, the param type, and the param name. We can also close the "Image Shader" group.
void
ShadertoyPlugin::updateExtra()
{
    // Copy what the last compilation extracted from the shader under the lock, then set the params
    // without holding it: setValue() is a host call, which may call changedParam() back, and
    // changedParam() takes the same non-recursive lock (C++ Core Guidelines CP.22).
    bool updateParams = false;
    ImageShaderParams extracted;
    {
        std::lock_guard<std::mutex> lock(_imageShaderMutex);
        // only do this if parameters were updated!
        updateParams = _imageShaderUpdateParams;
        if (updateParams) {
            _imageShaderUpdateParams = false;
            extracted = _imageShaderParams;
        }
    }
    {
        if (updateParams) {
            bool uniformsChanged = false;
            EditBlock eb(*this, kParamAuto);
            // Try to avoid setting parameters to the same value, since this maytrigger an unnecessary instancechanged on some hosts
            for (unsigned i = 0; i < NBINPUTS; ++i) {
                if ( extracted.inputEnabled[i] != _inputEnable[i]->getValue() ) {
                    _inputEnable[i]->setValue(extracted.inputEnabled[i]);
                }
                // (without a comment, they stay as they are)
                if ( !extracted.inputLabel[i].empty() ) {
                    setString(_inputLabel[i], extracted.inputLabel[i]);
                }
                if ( !extracted.inputHint[i].empty() ) {
                    setString(_inputHint[i], extracted.inputHint[i]);
                }
            }
            if ( extracted.hasMouse != _mouseParams->getValue() ) {
                _mouseParams->setValue(extracted.hasMouse);
            }
            unsigned paramCount = (std::min)( extracted.extraParameters.size() , _paramType.size() );
            if ( (int)paramCount != _paramCount->getValue() ) {
                _paramCount->setValue(paramCount);
                uniformsChanged = true;
            }
            for (unsigned i = 0; i < paramCount; ++i) {
                const ExtraParameter& p = extracted.extraParameters[i];
                UniformTypeEnum t = p.getType();
                bool nChanged = false; // did the param name change? (required shader recompilation to get the uniform address)
                bool tChanged = ( t != (UniformTypeEnum)_paramType[i]->getValue() );
                if (tChanged) {
                    _paramType[i]->setValue( (int)t );
                }
                string s;
                _paramName[i]->getValue(s);
                if (p.getName() != s) {
                    _paramName[i]->setValue( p.getName() );
                    nChanged = true;
                }
                _paramLabel[i]->getValue(s);
                if (p.getLabel() != s) {
                    _paramLabel[i]->setValue( p.getLabel() );
                }
                _paramHint[i]->getValue(s);
                if (p.getHint() != s) {
                    _paramHint[i]->setValue( p.getHint() );
                }
                uniformsChanged |= (tChanged || nChanged);
                switch (t) {
                case eUniformTypeNone: {
                    if (tChanged) {
                        _paramDefaultBool[i]->resetToDefault();
                        _paramDefaultInt[i]->resetToDefault();
                        _paramMinInt[i]->resetToDefault();
                        _paramMaxInt[i]->resetToDefault();
                        _paramDefaultFloat[i]->resetToDefault();
                        _paramMinFloat[i]->resetToDefault();
                        _paramMaxFloat[i]->resetToDefault();
                        _paramDefaultVec2[i]->resetToDefault();
                        _paramMinVec2[i]->resetToDefault();
                        _paramMaxVec2[i]->resetToDefault();
                        _paramDefaultVec3[i]->resetToDefault();
                        //_paramMinVec3[i]->resetToDefault();
                        //_paramMaxVec3[i]->resetToDefault();
                        _paramDefaultVec4[i]->resetToDefault();
                        //_paramMinVec4[i]->resetToDefault();
                        //_paramMaxVec4[i]->resetToDefault();
                    }
                    // do not fall through into the Bool case, which would set the bool default
                    break;
                }
                case eUniformTypeBool: {
                    if (tChanged) {
                        //_paramDefaultBool[i]->resetToDefault();
                        _paramDefaultInt[i]->resetToDefault();
                        _paramMinInt[i]->resetToDefault();
                        _paramMaxInt[i]->resetToDefault();
                        _paramDefaultFloat[i]->resetToDefault();
                        _paramMinFloat[i]->resetToDefault();
                        _paramMaxFloat[i]->resetToDefault();
                        _paramDefaultVec2[i]->resetToDefault();
                        _paramMinVec2[i]->resetToDefault();
                        _paramMaxVec2[i]->resetToDefault();
                        _paramDefaultVec3[i]->resetToDefault();
                        //_paramMinVec3[i]->resetToDefault();
                        //_paramMaxVec3[i]->resetToDefault();
                        _paramDefaultVec4[i]->resetToDefault();
                        //_paramMinVec4[i]->resetToDefault();
                        //_paramMaxVec4[i]->resetToDefault();
                    }
                    _paramDefaultBool[i]->setValue(p.getDefault().b);
                    break;
                }
                case eUniformTypeInt: {
                    if (tChanged) {
                        _paramDefaultBool[i]->resetToDefault();
                        //_paramDefaultInt[i]->resetToDefault();
                        //_paramMinInt[i]->resetToDefault();
                        //_paramMaxInt[i]->resetToDefault();
                        _paramDefaultFloat[i]->resetToDefault();
                        _paramMinFloat[i]->resetToDefault();
                        _paramMaxFloat[i]->resetToDefault();
                        _paramDefaultVec2[i]->resetToDefault();
                        _paramMinVec2[i]->resetToDefault();
                        _paramMaxVec2[i]->resetToDefault();
                        _paramDefaultVec3[i]->resetToDefault();
                        //_paramMinVec3[i]->resetToDefault();
                        //_paramMaxVec3[i]->resetToDefault();
                        _paramDefaultVec4[i]->resetToDefault();
                        //_paramMinVec4[i]->resetToDefault();
                        //_paramMaxVec4[i]->resetToDefault();
                    }
                    _paramDefaultInt[i]->setValue(p.getDefault().i);
                    _paramMinInt[i]->setValue(p.getMin().i);
                    _paramMaxInt[i]->setValue(p.getMax().i);
                    break;
                }
                case eUniformTypeFloat: {
                    if (tChanged) {
                        _paramDefaultBool[i]->resetToDefault();
                        _paramDefaultInt[i]->resetToDefault();
                        _paramMinInt[i]->resetToDefault();
                        _paramMaxInt[i]->resetToDefault();
                        //_paramDefaultFloat[i]->resetToDefault();
                        //_paramMinFloat[i]->resetToDefault();
                        //_paramMaxFloat[i]->resetToDefault();
                        _paramDefaultVec2[i]->resetToDefault();
                        _paramMinVec2[i]->resetToDefault();
                        _paramMaxVec2[i]->resetToDefault();
                        _paramDefaultVec3[i]->resetToDefault();
                        //_paramMinVec3[i]->resetToDefault();
                        //_paramMaxVec3[i]->resetToDefault();
                        _paramDefaultVec4[i]->resetToDefault();
                        //_paramMinVec4[i]->resetToDefault();
                        //_paramMaxVec4[i]->resetToDefault();
                    }
                    _paramDefaultFloat[i]->setValue(p.getDefault().f[0]);
                    _paramMinFloat[i]->setValue(p.getMin().f[0]);
                    _paramMaxFloat[i]->setValue(p.getMax().f[0]);
                    break;
                }
                case eUniformTypeVec2: {
                    if (tChanged) {
                        _paramDefaultBool[i]->resetToDefault();
                        _paramDefaultInt[i]->resetToDefault();
                        _paramMinInt[i]->resetToDefault();
                        _paramMaxInt[i]->resetToDefault();
                        _paramDefaultFloat[i]->resetToDefault();
                        _paramMinFloat[i]->resetToDefault();
                        _paramMaxFloat[i]->resetToDefault();
                        //_paramDefaultVec2[i]->resetToDefault();
                        //_paramMinVec2[i]->resetToDefault();
                        //_paramMaxVec2[i]->resetToDefault();
                        _paramDefaultVec3[i]->resetToDefault();
                        //_paramMinVec3[i]->resetToDefault();
                        //_paramMaxVec3[i]->resetToDefault();
                        _paramDefaultVec4[i]->resetToDefault();
                        //_paramMinVec4[i]->resetToDefault();
                        //_paramMaxVec4[i]->resetToDefault();
                    }
                    _paramDefaultVec2[i]->setValue(p.getDefault().f[0], p.getDefault().f[1]);
                    _paramMinVec2[i]->setValue(p.getMin().f[0], p.getMin().f[1]);
                    _paramMaxVec2[i]->setValue(p.getMax().f[0], p.getMax().f[1]);
                    break;
                }
                case eUniformTypeVec3: {
                    if (tChanged) {
                        _paramDefaultBool[i]->resetToDefault();
                        _paramDefaultInt[i]->resetToDefault();
                        _paramMinInt[i]->resetToDefault();
                        _paramMaxInt[i]->resetToDefault();
                        _paramDefaultFloat[i]->resetToDefault();
                        _paramMinFloat[i]->resetToDefault();
                        _paramMaxFloat[i]->resetToDefault();
                        _paramDefaultVec2[i]->resetToDefault();
                        _paramMinVec2[i]->resetToDefault();
                        _paramMaxVec2[i]->resetToDefault();
                        //_paramDefaultVec3[i]->resetToDefault();
                        ////_paramMinVec3[i]->resetToDefault();
                        ////_paramMaxVec3[i]->resetToDefault();
                        _paramDefaultVec4[i]->resetToDefault();
                        //_paramMinVec4[i]->resetToDefault();
                        //_paramMaxVec4[i]->resetToDefault();
                    }
                    _paramDefaultVec3[i]->setValue(p.getDefault().f[0], p.getDefault().f[1], p.getDefault().f[2]);
                    //_paramMinVec3[i]->setValue(p.getMin().f[0], p.getMin().f[1], p.getMin().f[2])
                    //_paramMaxVec3[i]->setValue(p.getMax().f[0], p.getMax().f[1], p.getMax().f[2]);
                    break;
                }
                case eUniformTypeVec4: {
                    if (tChanged) {
                        _paramDefaultBool[i]->resetToDefault();
                        _paramDefaultInt[i]->resetToDefault();
                        _paramMinInt[i]->resetToDefault();
                        _paramMaxInt[i]->resetToDefault();
                        _paramDefaultFloat[i]->resetToDefault();
                        _paramMinFloat[i]->resetToDefault();
                        _paramMaxFloat[i]->resetToDefault();
                        _paramDefaultVec2[i]->resetToDefault();
                        _paramMinVec2[i]->resetToDefault();
                        _paramMaxVec2[i]->resetToDefault();
                        _paramDefaultVec3[i]->resetToDefault();
                        //_paramMinVec3[i]->resetToDefault();
                        //_paramMaxVec3[i]->resetToDefault();
                        //_paramDefaultVec4[i]->resetToDefault();
                        ////_paramMinVec4[i]->resetToDefault();
                        ////_paramMaxVec4[i]->resetToDefault();
                    }
                    _paramDefaultVec4[i]->setValue(p.getDefault().f[0], p.getDefault().f[1], p.getDefault().f[2], p.getDefault().f[3]);
                    //_paramMinVec4[i]->setValue(p.getMin().f[0], p.getMin().f[1], p.getMin().f[2], p.getMin().f[3]);
                    //_paramMaxVec4[i]->setValue(p.getMax().f[0], p.getMax().f[1], p.getMax().f[2], p.getMax().f[3]);
                    break;
                }
                default: {
                    assert(false);
                    if (tChanged) {
                        _paramDefaultBool[i]->resetToDefault();
                        _paramDefaultInt[i]->resetToDefault();
                        _paramMinInt[i]->resetToDefault();
                        _paramMaxInt[i]->resetToDefault();
                        _paramDefaultFloat[i]->resetToDefault();
                        _paramMinFloat[i]->resetToDefault();
                        _paramMaxFloat[i]->resetToDefault();
                        _paramDefaultVec2[i]->resetToDefault();
                        _paramMinVec2[i]->resetToDefault();
                        _paramMaxVec2[i]->resetToDefault();
                        _paramDefaultVec3[i]->resetToDefault();
                        //_paramMinVec3[i]->resetToDefault();
                        //_paramMaxVec3[i]->resetToDefault();
                        _paramDefaultVec4[i]->resetToDefault();
                        //_paramMinVec4[i]->resetToDefault();
                        //_paramMaxVec4[i]->resetToDefault();
                    }
                }
                } // switch
            }
            for (unsigned i = extracted.extraParameters.size(); i < _paramType.size(); ++i) {
                bool tChanged = ( (UniformTypeEnum)_paramType[i]->getValue() != eUniformTypeNone );
                if (tChanged) {
                    _paramDefaultBool[i]->resetToDefault();
                    _paramDefaultInt[i]->resetToDefault();
                    _paramMinInt[i]->resetToDefault();
                    _paramMaxInt[i]->resetToDefault();
                    _paramDefaultFloat[i]->resetToDefault();
                    _paramMinFloat[i]->resetToDefault();
                    _paramMaxFloat[i]->resetToDefault();
                    _paramDefaultVec2[i]->resetToDefault();
                    _paramMinVec2[i]->resetToDefault();
                    _paramMaxVec2[i]->resetToDefault();
                    _paramDefaultVec3[i]->resetToDefault();
                    //_paramMinVec3[i]->resetToDefault();
                    //_paramMaxVec3[i]->resetToDefault();
                    _paramDefaultVec4[i]->resetToDefault();
                    //_paramMinVec4[i]->resetToDefault();
                    //_paramMaxVec4[i]->resetToDefault();
                }
            }
            _bbox->setValue( (int)extracted.bbox );
            resetParamsValues();
            if (uniformsChanged) {
                // mark that image shader must be recompiled on next render
                std::lock_guard<std::mutex> lock(_imageShaderMutex);
                ++_imageShaderUniformsID;
            }
        } // if (updateParams)
    }

    // update GUI
    unsigned paramCount = (std::max)( 0, (std::min)(_paramCount->getValue(), (int)_paramType.size()) );

    for (unsigned i = 0; i < paramCount; ++i) {
        UniformTypeEnum t = (UniformTypeEnum)_paramType[i]->getValue();
        if (t == eUniformTypeNone) {
            continue;
        }
        string name;
        string label;
        string hint;
        _paramName[i]->getValue(name);
        _paramLabel[i]->getValue(label);
        _paramHint[i]->getValue(hint);
        if ( label.empty() ) {
            label = name;
        }
#if 0
        if ( !name.empty() ) {
            if ( !hint.empty() ) {
                hint += '\n';
            }
            hint += "This parameter corresponds to 'uniform ";
            hint += mapUniformTypeToStr(t);
            hint += " " + name + "'.";
        }
#endif
        if ( name.empty() ) {
            _paramGroup[i]->setLabel( kGroupParameterLabel + unsignedToString(i) );
        } else {
            _paramGroup[i]->setLabel(name);
        }
        switch (t) {
        case eUniformTypeBool: {
            if ( !label.empty() ) {
                _paramValueBool[i]->setLabel(label);
            }
            if ( !hint.empty() ) {
                _paramValueBool[i]->setHint(hint);
            }
            bool v;
            _paramDefaultBool[i]->getValue(v);
            _paramValueBool[i]->setDefault(v);
            break;
        }
        case eUniformTypeInt: {
            if ( !label.empty() ) {
                _paramValueInt[i]->setLabel(label);
            }
            if ( !hint.empty() ) {
                _paramValueInt[i]->setHint(hint);
            }
            int v;
            _paramDefaultInt[i]->getValue(v);
            int vmin, vmax;
            _paramMinInt[i]->getValue(vmin);
            _paramMaxInt[i]->getValue(vmax);
            _paramValueInt[i]->setDefault(v);
            _paramValueInt[i]->setRange(vmin, vmax);
            _paramValueInt[i]->setDisplayRange(vmin, vmax);
            break;
        }
        case eUniformTypeFloat: {
            if ( !label.empty() ) {
                _paramValueFloat[i]->setLabel(label);
            }
            if ( !hint.empty() ) {
                _paramValueFloat[i]->setHint(hint);
            }
            double v;
            _paramDefaultFloat[i]->getValue(v);
            double vmin, vmax;
            _paramMinFloat[i]->getValue(vmin);
            _paramMaxFloat[i]->getValue(vmax);
            _paramValueFloat[i]->setDefault(v);
            _paramValueFloat[i]->setRange(vmin, vmax);
            _paramValueFloat[i]->setDisplayRange(vmin, vmax);
            break;
        }
        case eUniformTypeVec2: {
            if ( !label.empty() ) {
                _paramValueVec2[i]->setLabel(label);
            }
            if ( !hint.empty() ) {
                _paramValueVec2[i]->setHint(hint);
            }
            double v0, v1;
            _paramDefaultVec2[i]->getValue(v0, v1);
            double v0min, v1min, v0max, v1max;
            _paramMinVec2[i]->getValue(v0min, v1min);
            _paramMaxVec2[i]->getValue(v0max, v1max);
            _paramValueVec2[i]->setDefault(v0, v1);
            _paramValueVec2[i]->setRange(v0min, v1min, v0max, v1max);
            _paramValueVec2[i]->setDisplayRange(v0min, v1min, v0max, v1max);
            break;
        }
        case eUniformTypeVec3: {
            if ( !label.empty() ) {
                _paramValueVec3[i]->setLabel(label);
            }
            if ( !hint.empty() ) {
                _paramValueVec3[i]->setHint(hint);
            }
            double v0, v1, v2;
            _paramDefaultVec3[i]->getValue(v0, v1, v2);
            //double v0min, v1min, v2min, v0max, v1max, v2max;
            //_paramMinVec3[i]->getValue(v0min, v1min, v2min);
            //_paramMaxVec3[i]->getValue(v0max, v1max, v2max);
            _paramValueVec3[i]->setDefault(v0, v1, v2);
            //_paramValueVec3[i]->setRange(v0min, v1min, v2min, v0max, v1max, v2max);
            //_paramValueVec3[i]->setDisplayRange(v0min, v1min, v2min, v0max, v1max, v2max);
            break;
        }
        case eUniformTypeVec4: {
            if ( !label.empty() ) {
                _paramValueVec4[i]->setLabel(label);
            }
            if ( !hint.empty() ) {
                _paramValueVec4[i]->setHint(hint);
            }
            double v0, v1, v2, v3;
            _paramDefaultVec4[i]->getValue(v0, v1, v2, v3);
            //double v0min, v1min, v2min, v0max, v1max, v2max;
            //_paramMinVec4[i]->getValue(v0min, v1min, v2min);
            //_paramMaxVec4[i]->getValue(v0max, v1max, v2max);
            _paramValueVec4[i]->setDefault(v0, v1, v2, v3);
            //_paramValueVec4[i]->setRange(v0min, v1min, v2min, v0max, v1max, v2max);
            //_paramValueVec4[i]->setDisplayRange(v0min, v1min, v2min, v0max, v1max, v2max);
            break;
        }
        default:
            assert(false);
            break;
        } // switch
    }
} // ShadertoyPlugin::updateExtra

// reset the extra parameters to their default value
void
ShadertoyPlugin::resetParamsValues()
{
    //EditBlock eb(*this, kParamResetParams);
    unsigned paramCount = (std::max)( 0, (std::min)(_paramCount->getValue(), (int)_paramType.size()) );
    for (unsigned i = 0; i < paramCount; ++i) {
        UniformTypeEnum t = (UniformTypeEnum)_paramType[i]->getValue();
        if (t == eUniformTypeNone) {
            continue;
        }
        switch (t) {
        case eUniformTypeBool: {
            bool v;
            _paramDefaultBool[i]->getValue(v);
            _paramValueBool[i]->setValue(v);
            break;
        }
        case eUniformTypeInt: {
            int v;
            _paramDefaultInt[i]->getValue(v);
            _paramValueInt[i]->setValue(v);
            break;
        }
        case eUniformTypeFloat: {
            double v;
            _paramDefaultFloat[i]->getValue(v);
            _paramValueFloat[i]->setValue(v);
            break;
        }
        case eUniformTypeVec2: {
            double v0, v1;
            _paramDefaultVec2[i]->getValue(v0, v1);
            _paramValueVec2[i]->setValue(v0, v1);
            break;
        }
        case eUniformTypeVec3: {
            double v0, v1, v2;
            _paramDefaultVec3[i]->getValue(v0, v1, v2);
            _paramValueVec3[i]->setValue(v0, v1, v2);
            break;
        }
        case eUniformTypeVec4: {
            double v0, v1, v2, v3;
            _paramDefaultVec4[i]->getValue(v0, v1, v2, v3);
            _paramValueVec4[i]->setValue(v0, v1, v2, v3);
            break;
        }
        default:
            assert(false);
            break;
        }
    }
} // ShadertoyPlugin::resetParamsValues

void
ShadertoyPlugin::getSources(ShaderSources& sources) const
{
    for (int tab = 0; tab <= eTabCommon; ++tab) {
        _sources[tab]->getValue(sources[tab]);
    }
}

void
ShadertoyPlugin::setSources(const ShaderSources& sources)
{
    for (int tab = 0; tab <= eTabCommon; ++tab) {
        string previous;
        _sources[tab]->getValue(previous);
        if ( (tab == eTabImage) || (sources[tab] != previous) ) {
            _sources[tab]->setValue(sources[tab]);
        }
    }
}

// Set what the channels of the tabs read, and their filters and wrap modes, from the comments of the sources. What the
// comments don't give has its default value in a new shader, as well as the labels of the inputs; else it stays as the user
// may have set it, and updateExtra() sets the labels that the comments give.
void
ShadertoyPlugin::updateChannels(ShaderUpdateEnum update)
{
    ShaderSources sources;
    getSources(sources);
    const bool isNewShader = (update == eShaderUpdateNew);
    std::array<string, NBINPUTS> labels, hints; // of a new shader: those of Image, else of the first buffer that gives one
    for (int n = 0; n < NBTABS; ++n) {
        const int tab = (n == 0) ? (int)eTabImage : n - 1;
        for (unsigned i = 0; i < NBINPUTS; ++i) {
            TabChannel previous;
            previous.input = _channelInput[tab][i]->getValue();
            previous.filter = (FilterEnum)_channelFilter[tab][i]->getValue();
            previous.wrap = (WrapEnum)_channelWrap[tab][i]->getValue();
            // (Auto. Params keeps a buffer without a source, which the user may paste later)
            const bool isRemoved = (update == eShaderUpdateReload) && (previous.input >= NBINPUTS) && isBlank(sources[previous.input - NBINPUTS]);
            const TabChannel channel = getTabChannel(sources, tab, i, (isNewShader || isRemoved) ? nullptr : &previous);
            setChoice(_channelInput[tab][i], channel.input);
            setChoice(_channelFilter[tab][i], channel.filter);
            setChoice(_channelWrap[tab][i], channel.wrap);
            if ( (channel.input < NBINPUTS) && ( (tab == eTabImage) || !isBlank(sources[tab]) ) && usesChannel(sources, tab, i) ) {
                enableInput(channel.input);
                if ( labels[channel.input].empty() ) {
                    labels[channel.input] = channel.label;
                    hints[channel.input] = channel.hint;
                }
            }
        }
    }
    for (unsigned i = 0; isNewShader && i < NBINPUTS; ++i) {
        setString(_inputLabel[i], labels[i]);
        setString(_inputHint[i], hints[i]);
    }
    for (unsigned i = 0; !isNewShader && i < NBINPUTS; ++i) {
        // a label that named a buffer before it had a source
        string label;
        _inputLabel[i]->getValue(label);
        for (int tab = 0; tab < NBBUFFERS; ++tab) {
            if ( (label == tabName(tab)) && !isBlank(sources[tab]) ) {
                setString( _inputLabel[i], string() );
                setString( _inputHint[i], string() );
            }
        }
    }
    updateClips();
    updateVisibility();
}

// Without this, the channels that read this input are black.
void
ShadertoyPlugin::enableInput(int input)
{
    if ( !_inputEnable[input]->getValue() ) {
        _inputEnable[input]->setValue(true);
    }
}

// Set the sources to the contents of a file, the channels of its tabs, and the language to that of its "// Language:"
// comment (without one, WebGL 1 for a preset). Returns false, with a message, if the file can't be read.
bool
ShadertoyPlugin::loadImageShader(const string& fileName,
                                 bool isPreset,
                                 ShaderUpdateEnum update)
{
    std::ifstream t( fileName.c_str() );
    if ( !t.good() ) {
        sendMessage(Message::eMessageError, "", string("Error: Cannot open file ") + fileName);

        return false;
    }
    const string str( ( std::istreambuf_iterator<char>(t) ), std::istreambuf_iterator<char>() );
    ShaderSources sources;
    bool hasTabs;
    string error;
    if ( !splitTabs(str, sources, hasTabs, error) ) {
        sendMessage(Message::eMessageError, "", string("Error: Cannot load file ") + fileName + ": " + error);

        return false;
    }
    EditBlock eb(*this, isPreset ? kParamImageShaderPreset : kParamImageShaderFileName);
    setSources(sources);
    updateChannels(update);
    // here too, since a host may not call changedParam() for a source that does not change (Reload)
    ShaderLanguageEnum language = eShaderLanguageWebGL1;
    if (getLanguageInfo(str.c_str(), language) || isPreset) {
        _shaderLanguage->setValue(language);
    }

    return true;
}

void
ShadertoyPlugin::changedParam(const InstanceChangedArgs &args,
                              const string &paramName)
{
    const double time = args.time;
    const auto changedTab = [&]() { // the tab whose source this is, or -1
                                for (int tab = 0; tab <= eTabCommon; ++tab) {
                                    if ( paramName == sourceParamName(tab) ) {
                                        return tab;
                                    }
                                }

                                return -1;
                            } ();

    if ( (paramName == kParamBBox) && (args.reason == eChangeUserEdit) ) {
        updateVisibility();
    } else if (paramName == kParamFormat) {
        //the host does not handle the format itself, do it ourselves; a Format value that is not one of its
        //options (a corrupt project, a buggy host or a script, #506) leaves the size and PAR as they are
        setFormatSizeAndPar(_format->getValueAtTime(time), *_formatSize, *_formatPar);
    } else if ( (paramName == kParamImageShaderFileName) ||
                ( paramName == kParamImageShaderReload) ) {
        // load image shader from file
        string imageShaderFileName;
        _imageShaderFileName->getValueAtTime(time, imageShaderFileName);
        if ( !imageShaderFileName.empty() ) {
            loadImageShader(imageShaderFileName, false, (paramName == kParamImageShaderReload) ? eShaderUpdateReload : eShaderUpdateNew);
        }
    } else if (paramName == kParamImageShaderPresetDir) {
        string dir;
        _imageShaderPresetDir->getValue(dir);
        presetsFromDir(dir, _presets);
        _imageShaderPreset->resetOptions();
        _imageShaderPreset->appendOption("No preset");
        for (std::vector<ShadertoyPlugin::Preset>::iterator it = _presets.begin(); it != _presets.end(); ++it) {
            _imageShaderPreset->appendOption(it->description, it->filename);
        }
        _imageShaderPresetString->setValue("");
    } else if (paramName == kParamImageShaderPreset) {
        int preset = _imageShaderPreset->getValue() - 1;
        if ( preset >= 0 && preset < (int)_presets.size() ) {
            // load image shader from file
            string imageShaderFileName = _presets[preset].filename;
            if ( !imageShaderFileName.empty() ) {
                loadImageShader(imageShaderFileName, true, eShaderUpdateNew);
                std::string label;
                _imageShaderPreset->getOption(preset + 1, label);
                // keep only the preset name
                std::size_t found = label.rfind('/');
                if (found != std::string::npos) {
                    label = label.substr(found+1);
                }
                _imageShaderPresetString->setValue(label);
            }
            // same as kParamImageShaderCompile below, except ask for param update
            {
                std::lock_guard<std::mutex> lock(_imageShaderMutex);
                // mark that image shader must be recompiled on next render
                ++_imageShaderID;
                _imageShaderUpdateParams = true;
                _imageShaderCompiled = false;
            }
            _imageShaderCompile->setEnabled(false);
            // trigger a new render which updates params and inputs info
            clearPersistentMessage();
            _imageShaderTriggerRender->setValue(_imageShaderTriggerRender->getValueAtTime(time) + 1);
        }

    } else if (paramName == kParamImageShaderCompile) {
        {
            std::lock_guard<std::mutex> lock(_imageShaderMutex);
            // mark that image shader must be recompiled on next render
            ++_imageShaderID;
            _imageShaderUpdateParams = false;
            _imageShaderCompiled = false;
        }
        _imageShaderCompile->setEnabled(false);
        // trigger a new render
        clearPersistentMessage();
        _imageShaderTriggerRender->setValue(_imageShaderTriggerRender->getValueAtTime(time) + 1);
    } else if ( (paramName == kParamAuto) || (paramName == kParamImageShaderParamsUpdated) ) {
        if (paramName == kParamAuto) {
            // before the compilation, which finds the inputs of the node that the tabs read, and their labels
            EditBlock eb(*this, kParamAuto);
            updateChannels(eShaderUpdateAutoParams);
        }
        bool recompile = true;
        {
            std::lock_guard<std::mutex> lock(_imageShaderMutex);
            if (_imageShaderUpdateParams && _imageShaderCompiled) {
                _imageShaderCompiled = false; //_imageShaderUpdateParams is reset by updateExtra()
                recompile = false; // parameters were updated (second click in a host that doesn't support setValue() from render(), probably), we just need to update the Gui
            } else {
                // same as kParamImageShaderCompile above, except ask for param update
                // mark that image shader must be recompiled on next render
                ++_imageShaderID;
                _imageShaderUpdateParams = true;
                _imageShaderCompiled = false;
            }
        }
        if (recompile) {
            // same as kParamImageShaderCompile above
            _imageShaderCompile->setEnabled(false);
            // trigger a new render which updates params and inputs info
            clearPersistentMessage();
            _imageShaderTriggerRender->setValue(_imageShaderTriggerRender->getValueAtTime(time) + 1);
        } else {
            updateExtra();
            updateVisibility();
            updateClips();
        }
    } else if ( (paramName == kParamStartFrame) || (paramName == kParamMaxReplay) ) {
        clearPersistentMessage(); // it may ask to change them
    } else if (paramName == kParamResetBuffers) {
        freeFeedback();
        clearPersistentMessage();
        _imageShaderTriggerRender->setValue(_imageShaderTriggerRender->getValueAtTime(time) + 1);
    } else if (paramName == kParamResetParams) {
        EditBlock eb(*this, kParamResetParams);
        resetParamsValues();
    } else if (changedTab >= 0) {
        _imageShaderCompile->setEnabled(true);
        {
            // a "// Language: WebGL 2" comment
            string source;
            _sources[changedTab]->getValue(source);
            ShaderLanguageEnum language;
            if ( getLanguageInfo(source.c_str(), language) && ( _shaderLanguage->getValue() != (int)language ) ) {
                _shaderLanguage->setValue(language);
            }
        }
        updateVisibility(); // the channels that the tab uses
        if (args.reason == eChangeUserEdit) {
            if (_imageShaderPreset) {
                _imageShaderPreset->setValue(0);
            }
            if (_imageShaderPresetString) {
                _imageShaderPresetString->setValue("");
            }
        }
    } else if (paramName == kParamShaderLanguage) {
        // the next render compiles the source in this language: its error message may not hold anymore
        clearPersistentMessage();
    } else if ( starts_with(paramName, kParamInputSource) ||
                ( starts_with(paramName, "buffer") && (paramName.find("Input") != string::npos) ) ) {
        clearPersistentMessage(); // it may be about what the channels read
        const int input = (args.reason == eChangeUserEdit) ? fetchChoiceParam(paramName)->getValue() : NBINPUTS;
        if (input < NBINPUTS) {
            enableInput(input);
            updateClips();
        }
        updateVisibility();
    } else if ( ( (paramName == kParamCount) ||
                  starts_with(paramName, kParamName) ) && (args.reason == eChangeUserEdit) ) {
        {
            std::lock_guard<std::mutex> lock(_imageShaderMutex);
            // mark that image shader must be recompiled on next render
            ++_imageShaderUniformsID;
        }
        //updateExtra();
        updateVisibility();
    } else if (paramName == kParamMouseParams) {
        updateVisibility();
    } else if ( starts_with(paramName, kParamType) && (args.reason == eChangeUserEdit) ) {
        {
            std::lock_guard<std::mutex> lock(_imageShaderMutex);
            // mark that image shader must be recompiled on next render
            ++_imageShaderUniformsID;
        }
        //updateVisibilityParam(i, i < paramCount);
        updateVisibility();
    } else if ( ( starts_with(paramName, kParamName) ||
                  starts_with(paramName, kParamLabel) ||
                  starts_with(paramName, kParamHint) ||
                  starts_with(paramName, kParamDefault) ||
                  starts_with(paramName, kParamMin) ||
                  starts_with(paramName, kParamMax) ) && (args.reason == eChangeUserEdit) ) {
        updateExtra();
    } else if ( ( starts_with(paramName, kParamInputLabel) ||
                  starts_with(paramName, kParamInputHint) ) && (args.reason == eChangeUserEdit) ) {
        updateClips();
    } else if ( starts_with(paramName, kParamInputEnable) && (args.reason == eChangeUserEdit) ) {
        updateClips();
        updateVisibility();
    } else if (paramName == kParamRendererInfo) {
        string message;
        {
            std::lock_guard<std::mutex> lock(_rendererInfoMutex);
            message = _rendererInfo;
        }
        if ( message.empty() ) {
            sendMessage(Message::eMessageMessage, "", "OpenGL renderer info not yet available.\n"
                        "Please execute at least one image render and try again.");
        } else {
            sendMessage(Message::eMessageMessage, "", message);
        }
    } else if (paramName == kParamHelp) {
        sendMessage(Message::eMessageMessage, "", kPluginDescription);
#if defined(HAVE_OSMESA)
    } else if (paramName == kParamEnableGPU) {
        clearPersistentMessage(); // it may not hold for the other renderer
        setSupportsOpenGLRender( _enableGPU->getValueAtTime(args.time) );
        {
            std::lock_guard<std::mutex> lock(_rendererInfoMutex);
            _rendererInfo.clear();
        }
    } else if (paramName == kParamCPUDriver) {
        {
            std::lock_guard<std::mutex> lock(_rendererInfoMutex);
            _rendererInfo.clear();
        }
#endif
    }
} // ShadertoyPlugin::changedParam

#if defined(HAVE_OSMESA)
const std::vector<ShadertoyPlugin::CPUDriverEnum>&
ShadertoyPlugin::cpuDriverOptions()
{
    static const std::vector<CPUDriverEnum> drivers = {
#ifdef OFX_OSMESA_HAS_SOFTPIPE
        eCPUDriverSoftPipe,
#endif
#ifdef OFX_OSMESA_HAS_LLVMPIPE
        eCPUDriverLLVMPipe,
#endif
#ifdef OFX_OSMESA_HAS_SWR
        eCPUDriverSWR,
#endif
    };

    return drivers;
}

int
ShadertoyPlugin::cpuDriverDefaultOption()
{
    const std::vector<CPUDriverEnum>& drivers = cpuDriverOptions();
    for (std::size_t i = 0; i < drivers.size(); ++i) {
        if (drivers[i] == kParamCPUDriverDefault) {
            return static_cast<int>(i);
        }
    }

    return 0;
}

ShadertoyPlugin::CPUDriverEnum
ShadertoyPlugin::cpuDriverOfOption(int index)
{
    const std::vector<CPUDriverEnum>& drivers = cpuDriverOptions();
    if ( (index < 0) || ( index >= static_cast<int>( drivers.size() ) ) ) {
        index = cpuDriverDefaultOption();
    }

    return drivers[index];
}

#endif // HAVE_OSMESA

mDeclarePluginFactory(ShadertoyPluginFactory, {ofxsThreadSuiteCheck();}, {});
#if 0
void
ShadertoyPluginFactory::load()
{
    // we can't be used on hosts that don't support the OpenGL suite
    // returning an error here causes a blank menu entry in Nuke
    //#if defined(OFX_SUPPORTS_OPENGLRENDER) && !defined(HAVE_OSMESA)
    //const ImageEffectHostDescription &hostDescription = *getImageEffectHostDescription();
    //if (!hostDescription.supportsOpenGLRender) {
    //    throwHostMissingSuiteException(kOfxOpenGLRenderSuite);
    //}
    //#endif
}
#endif

void
ShadertoyPluginFactory::describe(ImageEffectDescriptor &desc)
{
    // returning an error here crashes Nuke
    //#if defined(OFX_SUPPORTS_OPENGLRENDER) && !defined(HAVE_OSMESA)
    //const ImageEffectHostDescription &hostDescription = *getImageEffectHostDescription();
    //if (!hostDescription.supportsOpenGLRender) {
    //    throwHostMissingSuiteException(kOfxOpenGLRenderSuite);
    //}
    //#endif

    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    if ( desc.getPropertySet().propGetDimension(kNatronOfxPropDescriptionIsMarkdown, false) ) {
        desc.setPluginDescription(kPluginDescriptionMarkdown, false);
        desc.setDescriptionIsMarkdown(true);
    } else {
        desc.setPluginDescription(kPluginDescription);
    }

    // add the supported contexts
    desc.addSupportedContext(eContextGenerator);
    desc.addSupportedContext(eContextFilter);
    desc.addSupportedContext(eContextGeneral);

    // add supported pixel depths
    desc.addSupportedBitDepth(eBitDepthUByte);
    desc.addSupportedBitDepth(eBitDepthUShort);
    desc.addSupportedBitDepth(eBitDepthFloat);

    // set a few flags
    desc.setSingleInstance(false);
    desc.setHostFrameThreading(false);
    desc.setSupportsMultiResolution(kSupportsMultiResolution);
    desc.setSupportsTiles(kSupportsTiles);
    desc.setTemporalClipAccess(true); // for a buffer that reads its previous image, and an input of the node
    // We can render both fields in a fielded images in one hit if there is no animation
    // So set the flag that allows us to do this
    desc.setRenderTwiceAlways(false);
    desc.setSupportsMultipleClipPARs(kSupportsMultipleClipPARs);
    // say we can support multiple pixel depths and let the clip preferences action deal with it all.
    desc.setSupportsMultipleClipDepths(kSupportsMultipleClipDepths);
    // we support OpenGL rendering (could also say "needed" here)
#ifdef OFX_SUPPORTS_OPENGLRENDER
#ifdef HAVE_OSMESA
    desc.setSupportsOpenGLRender(true);
#else
    desc.setNeedsOpenGLRender(true);
    desc.setSupportsRenderQuality(true);

    /*
     * If a host supports OpenGL rendering then it flags this with the string
     * property ::kOfxImageEffectOpenGLRenderSupported on its descriptor property
     * set. Effects that cannot run without OpenGL support should examine this in
     * ::kOfxActionDescribe action and return a ::kOfxStatErrMissingHostFeature
     * status flag if it is not set to "true".
     */
    const ImageEffectHostDescription &hostDescription = *getImageEffectHostDescription();
    if (!hostDescription.supportsOpenGLRender) {
        throwSuiteStatusException(kOfxStatErrMissingHostFeature);
    }
#endif
#endif
#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone);
#endif

    desc.setRenderThreadSafety(eRenderFullySafe);
} // ShadertoyPluginFactory::describe

static void
defineBooleanSub(ImageEffectDescriptor &desc,
                 const string& nb,
                 const string& name,
                 const string& label,
                 const string& hint,
                 bool isExtraParam,
                 PageParamDescriptor *page,
                 GroupParamDescriptor *group)
{
    BooleanParamDescriptor* param = desc.defineBooleanParam(name + nb);

    param->setLabel(label + nb);
    param->setHint(hint);
    param->setEvaluateOnChange(isExtraParam);
    param->setAnimates(isExtraParam);
    if (page) {
        page->addChild(*param);
    }
    if (group) {
        param->setParent(*group);
    }
}

static void
defineBoolean(ImageEffectDescriptor &desc,
              const string& nb,
              PageParamDescriptor *page,
              GroupParamDescriptor *group)
{
    defineBooleanSub(desc, nb, kParamDefaultBool, kParamDefaultLabel, kParamDefaultHint, false, page, group);
}

static void
defineIntSub(ImageEffectDescriptor &desc,
             const string& nb,
             const string& name,
             const string& label,
             const string& hint,
             bool isExtraParam,
             int defaultValue,
             PageParamDescriptor *page,
             GroupParamDescriptor *group)
{
    IntParamDescriptor* param = desc.defineIntParam(name + nb);

    param->setLabel(label + nb);
    param->setHint(hint);
    param->setDefault(defaultValue);
    param->setEvaluateOnChange(isExtraParam);
    param->setAnimates(isExtraParam);
    if (page) {
        page->addChild(*param);
    }
    if (group) {
        param->setParent(*group);
    }
}

static void
defineInt(ImageEffectDescriptor &desc,
          const string& nb,
          PageParamDescriptor *page,
          GroupParamDescriptor *group)
{
    defineIntSub(desc, nb, kParamDefaultInt, kParamDefaultLabel, kParamDefaultHint, false, 0, page, group);
    defineIntSub(desc, nb, kParamMinInt, kParamMinLabel, kParamMinHint, false, INT_MIN, page, group);
    defineIntSub(desc, nb, kParamMaxInt, kParamMaxLabel, kParamMaxHint, false, INT_MAX, page, group);
}

static void
defineDoubleSub(ImageEffectDescriptor &desc,
                const string& nb,
                const string& name,
                const string& label,
                const string& hint,
                bool isExtraParam,
                double defaultValue,
                PageParamDescriptor *page,
                GroupParamDescriptor *group)
{
    DoubleParamDescriptor* param = desc.defineDoubleParam(name + nb);

    param->setLabel(label + nb);
    param->setHint(hint);
    param->setDefault(defaultValue);
    param->setDoubleType(eDoubleTypePlain);
    param->setEvaluateOnChange(isExtraParam);
    param->setAnimates(isExtraParam);
    if (page) {
        page->addChild(*param);
    }
    if (group) {
        param->setParent(*group);
    }
}

static void
defineDouble(ImageEffectDescriptor &desc,
             const string& nb,
             PageParamDescriptor *page,
             GroupParamDescriptor *group)
{
    defineDoubleSub(desc, nb, kParamDefaultFloat, kParamDefaultLabel, kParamDefaultHint, false, 0, page, group);
    defineDoubleSub(desc, nb, kParamMinFloat, kParamMinLabel, kParamMinHint, false, -DBL_MAX, page, group);
    defineDoubleSub(desc, nb, kParamMaxFloat, kParamMaxLabel, kParamMaxHint, false, DBL_MAX, page, group);
}

static void
defineDouble2DSub(ImageEffectDescriptor &desc,
                  const string& nb,
                  const string& name,
                  const string& label,
                  const string& hint,
                  bool isExtraParam,
                  double defaultValue,
                  PageParamDescriptor *page,
                  GroupParamDescriptor *group)
{
    Double2DParamDescriptor* param = desc.defineDouble2DParam(name + nb);

    param->setLabel(label + nb);
    param->setHint(hint);
    param->setDefault(defaultValue, defaultValue);
    param->setDoubleType(eDoubleTypePlain);
    param->setEvaluateOnChange(isExtraParam);
    param->setAnimates(isExtraParam);
    if (page) {
        page->addChild(*param);
    }
    if (group) {
        param->setParent(*group);
    }
}

static void
defineDouble2D(ImageEffectDescriptor &desc,
               const string& nb,
               PageParamDescriptor *page,
               GroupParamDescriptor *group)
{
    defineDouble2DSub(desc, nb, kParamDefaultVec2, kParamDefaultLabel, kParamDefaultHint, false, 0, page, group);
    defineDouble2DSub(desc, nb, kParamMinVec2, kParamMinLabel, kParamMinHint, false, -DBL_MAX, page, group);
    defineDouble2DSub(desc, nb, kParamMaxVec2, kParamMaxLabel, kParamMaxHint, false, DBL_MAX, page, group);
}

static void
defineDouble3DSub(ImageEffectDescriptor &desc,
                  const string& nb,
                  const string& name,
                  const string& label,
                  const string& hint,
                  bool isExtraParam,
                  double defaultValue,
                  PageParamDescriptor *page,
                  GroupParamDescriptor *group)
{
    RGBParamDescriptor* param = desc.defineRGBParam(name + nb);

    param->setLabel(label + nb);
    param->setHint(hint);
    param->setRange(-DBL_MAX, -DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX);
    param->setDisplayRange(-DBL_MAX, -DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX);
    param->setDefault(defaultValue, defaultValue, defaultValue);
    param->setEvaluateOnChange(isExtraParam);
    param->setAnimates(isExtraParam);
    if (page) {
        page->addChild(*param);
    }
    if (group) {
        param->setParent(*group);
    }
}

static void
defineDouble3D(ImageEffectDescriptor &desc,
               const string& nb,
               PageParamDescriptor *page,
               GroupParamDescriptor *group)
{
    defineDouble3DSub(desc, nb, kParamDefaultVec3, kParamDefaultLabel, kParamDefaultHint, false, 0, page, group);
    //defineDouble3DSub(desc, nb, kParamMinVec3, kParamMinLabel, kParamMinHint, false, -DBL_MAX, page, group);
    //defineDouble3DSub(desc, nb, kParamMaxVec3, kParamMaxLabel, kParamMaxHint, false, DBL_MAX, page, group);
}

static void
defineRGBASub(ImageEffectDescriptor &desc,
              const string& nb,
              const string& name,
              const string& label,
              const string& hint,
              bool isExtraParam,
              double defaultValue,
              PageParamDescriptor *page,
              GroupParamDescriptor *group)
{
    RGBAParamDescriptor* param = desc.defineRGBAParam(name + nb);

    param->setLabel(label + nb);
    param->setHint(hint);
    param->setRange(-DBL_MAX, -DBL_MAX, -DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX);
    param->setDisplayRange(-DBL_MAX, -DBL_MAX, -DBL_MAX, -DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX, DBL_MAX);
    param->setDefault(defaultValue, defaultValue, defaultValue, defaultValue);
    param->setEvaluateOnChange(isExtraParam);
    param->setAnimates(isExtraParam);
    if (page) {
        page->addChild(*param);
    }
    if (group) {
        param->setParent(*group);
    }
}

static void
defineRGBA(ImageEffectDescriptor &desc,
           const string& nb,
           PageParamDescriptor *page,
           GroupParamDescriptor *group)
{
    defineRGBASub(desc, nb, kParamDefaultVec4, kParamDefaultLabel, kParamDefaultHint, false, 0, page, group);
    //defineRGBASub(desc, nb, kParamMinVec4, kParamMinLabel, kParamMinHint, false, -DBL_MAX, page, group);
    //defineRGBASub(desc, nb, kParamMaxVec4, kParamMaxLabel, kParamMaxHint, false, DBL_MAX, page, group);
}

// The input, the filter or the wrap mode of a channel of a tab
static ChoiceParamDescriptor*
defineChannelChoice(ImageEffectDescriptor &desc,
                    int tab,
                    const char* name,
                    unsigned channel,
                    PageParamDescriptor *page,
                    GroupParamDescriptor *group)
{
    ChoiceParamDescriptor* param = desc.defineChoiceParam( channelParamName(tab, name, channel) );

    param->setAnimates(false);
    if (page) {
        page->addChild(*param);
    }
    if (group) {
        param->setParent(*group);
    }

    return param;
}

static void
defineChannelInput(ImageEffectDescriptor &desc,
                   int tab,
                   unsigned channel,
                   PageParamDescriptor *page,
                   GroupParamDescriptor *group)
{
    ChoiceParamDescriptor* param = defineChannelChoice(desc, tab, kParamInputSource, channel, page, group);

    // (the channels of Image are on a line that starts with the name of the channel)
    param->setLabel( (tab == eTabImage) ? string(kParamInputSourceLabel) : (kClipChannel + unsignedToString(channel)) );
    param->setHint(kParamInputSourceHint);
    for (unsigned i = 0; i < NBINPUTS; ++i) {
        const string nb = unsignedToString(i);
        param->appendOption(kParamInputSourceOptionIChannel + nb, kParamInputSourceOptionIChannelHint + nb + '.', kParamInputSourceOptionIChannel + nb);
    }
    for (int buffer = 0; buffer < NBBUFFERS; ++buffer) {
        param->appendOption( tabName(buffer), string("The image of ") + tabName(buffer) + '.', tabParamName(buffer, "") );
    }
    param->setDefault(channel);
    param->setLayoutHint(eLayoutHintNoNewLine, 1);
}

static void
defineChannelFilter(ImageEffectDescriptor &desc,
                    int tab,
                    unsigned channel,
                    PageParamDescriptor *page,
                    GroupParamDescriptor *group)
{
    ChoiceParamDescriptor* param = defineChannelChoice(desc, tab, kParamInputFilter, channel, page, group);

    param->setLabel(kParamInputFilterLabel);
    param->setHint(kParamInputFilterHint);
    assert(param->getNOptions() == (int)ShadertoyPlugin::eFilterNearest);
    param->appendOption(kParamInputFilterOptionNearest);
    assert(param->getNOptions() == (int)ShadertoyPlugin::eFilterLinear);
    param->appendOption(kParamInputFilterOptionLinear);
    assert(param->getNOptions() == (int)ShadertoyPlugin::eFilterMipmap);
    param->appendOption(kParamInputFilterOptionMipmap);
    assert(param->getNOptions() == (int)ShadertoyPlugin::eFilterAnisotropic);
    param->appendOption(kParamInputFilterOptionAnisotropic);
    param->setDefault( (tab == eTabImage) ? (int)ShadertoyPlugin::eFilterMipmap : (int)ShadertoyPlugin::eFilterLinear );
    param->setLayoutHint(eLayoutHintNoNewLine, 1);
}

static void
defineChannelWrap(ImageEffectDescriptor &desc,
                  int tab,
                  unsigned channel,
                  PageParamDescriptor *page,
                  GroupParamDescriptor *group)
{
    ChoiceParamDescriptor* param = defineChannelChoice(desc, tab, kParamInputWrap, channel, page, group);

    param->setLabelAndHint(kParamInputWrapLabel);
    assert(param->getNOptions() == (int)ShadertoyPlugin::eWrapRepeat);
    param->appendOption(kParamInputWrapOptionRepeat);
    assert(param->getNOptions() == (int)ShadertoyPlugin::eWrapClamp);
    param->appendOption(kParamInputWrapOptionClamp);
    assert(param->getNOptions() == (int)ShadertoyPlugin::eWrapMirror);
    param->appendOption(kParamInputWrapOptionMirror);
    param->setDefault( (tab == eTabImage) ? (int)ShadertoyPlugin::eWrapRepeat : (int)ShadertoyPlugin::eWrapClamp );
}

// The group of Common or of a buffer, inside the group Image Shader: its source, and the channels of a buffer
static void
defineTab(ImageEffectDescriptor &desc,
          int tab,
          PageParamDescriptor *page,
          GroupParamDescriptor *parent)
{
    const bool isCommon = (tab == eTabCommon);
    GroupParamDescriptor* group = desc.defineGroupParam( isCommon ? string(kGroupCommon) : tabParamName(tab, "Group") );

    if (group) {
        group->setLabel( tabName(tab) );
        group->setOpen(false);
        if (page) {
            page->addChild(*group);
        }
        if (parent) {
            group->setParent(*parent);
        }
    }
    {
        StringParamDescriptor* param = desc.defineStringParam( sourceParamName(tab) );
        param->setLabel( string(tabName(tab)) + " Source" );
        param->setHint(isCommon ? kParamCommonSourceHint : kParamBufferSourceHint);
        param->setStringType(eStringTypeMultiLine);
        param->setEvaluateOnChange(false); // render is triggered using kParamImageShaderTriggerRender
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
        if (group) {
            param->setParent(*group);
        }
    }
    for (unsigned i = 0; !isCommon && i < NBINPUTS; ++i) {
        defineChannelInput(desc, tab, i, page, group);
        defineChannelFilter(desc, tab, i, page, group);
        defineChannelWrap(desc, tab, i, page, group);
    }
}

void
ShadertoyPluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                          ContextEnum context)
{
    const ImageEffectHostDescription &hostDescription = *getImageEffectHostDescription();
#if defined(OFX_SUPPORTS_OPENGLRENDER) && !defined(HAVE_OSMESA)
    if (!hostDescription.supportsOpenGLRender) {
        throwHostMissingSuiteException(kOfxOpenGLRenderSuite);
    }
#endif

    // parse the Shadertoy.txt file from the resources to fetch the presets
    string resourcesPath = desc.getPropertySet().propGetString(kOfxPluginPropFilePath, /*throwOnFailure=*/false) + "/Contents/Resources";
    presetsFromDir(resourcesPath + "/presets/default", gPresetsDefault);


    // Source clip only in the filter context
    // create the mandated source clip
    {
        ClipDescriptor *srcClip = desc.defineClip( (context == eContextFilter) ?
                                                   kOfxImageEffectSimpleSourceClipName :
                                                   kClipChannel "0" );
        srcClip->addSupportedComponent(ePixelComponentRGBA);
        srcClip->addSupportedComponent(ePixelComponentAlpha);
        srcClip->setTemporalClipAccess(true);
        srcClip->setSupportsTiles(kSupportsTiles);
        srcClip->setIsMask(false);
        srcClip->setOptional( !(context == eContextFilter) );
    }
    for (unsigned i = 1; i < NBINPUTS; ++i) {
        string iChannelX(kClipChannel);
        iChannelX += unsignedToString(i);
        ClipDescriptor *srcClip = desc.defineClip(iChannelX);
        srcClip->addSupportedComponent(ePixelComponentRGBA);
        srcClip->addSupportedComponent(ePixelComponentAlpha);
        srcClip->setTemporalClipAccess(true);
        srcClip->setSupportsTiles(kSupportsTiles);
        srcClip->setIsMask(false);
        srcClip->setOptional(true);
    }
    // create the mandated output clip
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentAlpha);
    dstClip->setSupportsTiles(kSupportsTiles);

    // make some pages and to things in
    PageParamDescriptor *page = desc.definePageParam("Controls");

    {
        Double2DParamDescriptor* param = desc.defineDouble2DParam(kParamMousePosition);
        param->setLabel(kParamMousePositionLabel);
        param->setHint(kParamMousePositionHint);
        param->setDoubleType(eDoubleTypeXYAbsolute);
        param->setUseHostNativeOverlayHandle(true);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        Double2DParamDescriptor* param = desc.defineDouble2DParam(kParamMouseClick);
        param->setLabel(kParamMouseClickLabel);
        param->setHint(kParamMouseClickHint);
        param->setDoubleType(eDoubleTypeXYAbsolute);
        param->setDefault(1.,1.);
        param->setUseHostNativeOverlayHandle(true);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamMousePressed);
        param->setLabel(kParamMousePressedLabel);
        param->setHint(kParamMousePressedHint);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }

    const unsigned int nbuniforms = (hostDescription.hostName == "uk.co.thefoundry.nuke" && hostDescription.versionMajor == 7) ? SHADERTOY_NBUNIFORMS_NUKE7 : NBUNIFORMS; //if more than 7, Nuke 7's parameter page goes blank when unfolding the Extra Parameters group
    for (unsigned i = 0; i < nbuniforms; ++i) {
        // generate the number string
        string nb = unsignedToString(i);
        defineBooleanSub(desc, nb, kParamValueBool, kParamValueLabel, kParamValueHint, true, page, NULL);
        defineIntSub(desc, nb, kParamValueInt, kParamValueLabel, kParamValueHint, true, 0, page, NULL);
        defineDoubleSub(desc, nb, kParamValueFloat, kParamValueLabel, kParamValueHint, true, 0, page, NULL);
        defineDouble2DSub(desc, nb, kParamValueVec2, kParamValueLabel, kParamValueHint, true, 0, page, NULL);
        defineDouble3DSub(desc, nb, kParamValueVec3, kParamValueLabel, kParamValueHint, true, 0, page, NULL);
        defineRGBASub(desc, nb, kParamValueVec4, kParamValueLabel, kParamValueHint, true, 0, page, NULL);
    }

    {
        GroupParamDescriptor* group = desc.defineGroupParam(kGroupImageShader);
        if (group) {
            group->setLabel(kGroupImageShaderLabel);
            group->setOpen(false);
            //group->setAsTab();
            if (page) {
                page->addChild(*group);
            }
        }

        {
            StringParamDescriptor* param = desc.defineStringParam(kParamImageShaderFileName);
            param->setLabel(kParamImageShaderFileNameLabel);
            param->setHint(kParamImageShaderFileNameHint);
            param->setStringType(eStringTypeFilePath);
            param->setFilePathExists(true);
            param->setLayoutHint(eLayoutHintNoNewLine, 1);
            param->setEvaluateOnChange(false); // render is triggered using kParamImageShaderTriggerRender
            param->setAnimates(false);
            if (page) {
                page->addChild(*param);
            }
            if (group) {
                param->setParent(*group);
            }
        }

        {
            PushButtonParamDescriptor* param = desc.definePushButtonParam(kParamImageShaderReload);
            param->setLabel(kParamImageShaderReloadLabel);
            param->setHint(kParamImageShaderReloadHint);
            if (page) {
                page->addChild(*param);
            }
            if (group) {
                param->setParent(*group);
            }
        }

        if ( !gPresetsDefault.empty() ) {
            StringParamDescriptor* param = desc.defineStringParam(kParamImageShaderPresetDir);
            param->setLabel(kParamImageShaderPresetDirLabel);
            string hint = kParamImageShaderPresetDirHint;
            replace(hint, "PRESETS_DIR", resourcesPath + "/presets");
            param->setHint(hint);
            param->setStringType(eStringTypeDirectoryPath);
            param->setDefault(resourcesPath + "/presets/default");
            param->setEnabled(getImageEffectHostDescription()->isNatron);
            param->setFilePathExists(true);
            param->setEvaluateOnChange(false); // render is triggered using kParamImageShaderTriggerRender
            param->setAnimates(false);
            if (page) {
                page->addChild(*param);
            }
            if (group) {
                param->setParent(*group);
            }
        }
        if ( !gPresetsDefault.empty() ) {
            ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamImageShaderPreset);
            param->setLabel(kParamImageShaderPresetLabel);
            string hint = kParamImageShaderPresetHint;
            replace(hint, "PRESETS_DIR", resourcesPath + "/presets");
            param->setHint(hint);
            param->setCascading(true);
            param->appendOption("No preset");
            for (std::vector<ShadertoyPlugin::Preset>::iterator it = gPresetsDefault.begin(); it != gPresetsDefault.end(); ++it) {
                param->appendOption(it->description);
            }
            param->setEvaluateOnChange(false); // render is triggered using kParamImageShaderTriggerRender
            param->setAnimates(false);
            if (page) {
                page->addChild(*param);
            }
            if (group) {
                param->setParent(*group);
            }
        }
        // imageShaderPresetString
        if ( !gPresetsDefault.empty() ) {
            StringParamDescriptor* param = desc.defineStringParam(kNatronOfxParamStringSublabelName);
            param->setIsSecretAndDisabled(true); // always secret
            param->setIsPersistent(false);
            param->setEvaluateOnChange(false);
            if (page) {
                page->addChild(*param);
            }
        }

        {
            ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamShaderLanguage);
            param->setLabel(kParamShaderLanguageLabel);
            param->setHint(kParamShaderLanguageHint);
            assert(param->getNOptions() == ShadertoyPlugin::eShaderLanguageWebGL1);
            param->appendOption(kParamShaderLanguageOptionWebGL1);
            assert(param->getNOptions() == ShadertoyPlugin::eShaderLanguageWebGL2);
            param->appendOption(kParamShaderLanguageOptionWebGL2);
            param->setDefault(ShadertoyPlugin::eShaderLanguageWebGL1);
            param->setAnimates(false);
            if (page) {
                page->addChild(*param);
            }
            if (group) {
                param->setParent(*group);
            }
        }

        {
            StringParamDescriptor* param = desc.defineStringParam(kParamImageShaderSource);
            param->setLabel(kParamImageShaderSourceLabel);
            param->setHint(kParamImageShaderSourceHint);
            param->setStringType(eStringTypeMultiLine);
            param->setDefault(kParamImageShaderDefault);
            param->setEvaluateOnChange(false); // render is triggered using kParamImageShaderTriggerRender
            param->setAnimates(false);
            if (page) {
                page->addChild(*param);
            }
            if (group) {
                param->setParent(*group);
            }
        }

        defineTab(desc, eTabCommon, page, group);
        for (int tab = 0; tab < NBBUFFERS; ++tab) {
            defineTab(desc, tab, page, group);
        }
        {
            IntParamDescriptor* param = desc.defineIntParam(kParamStartFrame);
            param->setLabel(kParamStartFrameLabel);
            param->setHint(kParamStartFrameHint);
            param->setRange(INT_MIN, INT_MAX);
            param->setDisplayRange(0, 100);
            param->setDefault(0);
            param->setAnimates(false);
            param->setLayoutHint(eLayoutHintNoNewLine, 1);
            if (page) {
                page->addChild(*param);
            }
            if (group) {
                param->setParent(*group);
            }
        }
        {
            IntParamDescriptor* param = desc.defineIntParam(kParamMaxReplay);
            param->setLabel(kParamMaxReplayLabel);
            param->setHint(kParamMaxReplayHint);
            param->setRange(0, INT_MAX);
            param->setDisplayRange(0, 10000);
            param->setDefault(1000);
            param->setAnimates(false);
            param->setLayoutHint(eLayoutHintNoNewLine, 1);
            if (page) {
                page->addChild(*param);
            }
            if (group) {
                param->setParent(*group);
            }
        }
        {
            PushButtonParamDescriptor* param = desc.definePushButtonParam(kParamResetBuffers);
            param->setLabel(kParamResetBuffersLabel);
            param->setHint(kParamResetBuffersHint);
            if (page) {
                page->addChild(*param);
            }
            if (group) {
                param->setParent(*group);
            }
        }

        {
            PushButtonParamDescriptor* param = desc.definePushButtonParam(kParamImageShaderCompile);
            param->setLabel(kParamImageShaderCompileLabel);
            param->setHint(kParamImageShaderCompileHint);
            param->setLayoutHint(eLayoutHintNoNewLine, 1);
            if (page) {
                page->addChild(*param);
            }
            if (group) {
                param->setParent(*group);
            }
        }

        {
            PushButtonParamDescriptor* param = desc.definePushButtonParam(kParamAuto);
            param->setLabel(kParamAutoLabel);
            param->setHint(kParamAutoHint);
            param->setLayoutHint(eLayoutHintNoNewLine, 1);
            if (page) {
                page->addChild(*param);
            }
            if (group) {
                param->setParent(*group);
            }
        }

        {
            PushButtonParamDescriptor* param = desc.definePushButtonParam(kParamResetParams);
            param->setLabel(kParamResetParamsLabel);
            param->setHint(kParamResetParamsHint);
            if (page) {
                page->addChild(*param);
            }
            if (group) {
                param->setParent(*group);
            }
        }

        {
            // a dummy boolean parameter, used to trigger a new render when the shader is to be recompiled
            IntParamDescriptor* param = desc.defineIntParam(kParamImageShaderTriggerRender);
            param->setEvaluateOnChange(true);
            param->setAnimates(false);
            param->setIsSecretAndDisabled(true);
            param->setIsPersistent(false);
            if (page) {
                page->addChild(*param);
            }
            if (group) {
                param->setParent(*group);
            }
        }

        {
            // a dummy boolean parameter, used to update parameters GUI when the shader was recompiled
            BooleanParamDescriptor* param = desc.defineBooleanParam(kParamImageShaderParamsUpdated);
            param->setEvaluateOnChange(false);
            param->setAnimates(false);
            param->setIsSecretAndDisabled(true);
            param->setIsPersistent(false);
            if (page) {
                page->addChild(*param);
            }
            if (group) {
                param->setParent(*group);
            }
        }

        for (unsigned i = 0; i < NBINPUTS; ++i) {
            string nb = unsignedToString(i);
            {
                StringParamDescriptor* param = desc.defineStringParam(kParamInputName + nb);
                param->setLabel("");
                param->setDefault(kClipChannel + nb);
                param->setStringType(eStringTypeLabel);
                param->setLayoutHint(eLayoutHintNoNewLine, 1);
                if (page) {
                    page->addChild(*param);
                }
                if (group) {
                    param->setParent(*group);
                }
            }
            {
                BooleanParamDescriptor* param = desc.defineBooleanParam(kParamInputEnable + nb);
                param->setLabel(kParamInputEnableLabel);
                param->setHint(kParamInputEnableHint);
                param->setDefault(true);
                param->setAnimates(false);
                param->setLayoutHint(eLayoutHintNoNewLine, 1);
                if (page) {
                    page->addChild(*param);
                }
                if (group) {
                    param->setParent(*group);
                }
            }
            defineChannelInput(desc, eTabImage, i, page, group);
            defineChannelFilter(desc, eTabImage, i, page, group);
            defineChannelWrap(desc, eTabImage, i, page, group);
            {
                StringParamDescriptor* param = desc.defineStringParam(kParamInputLabel + nb);
                param->setLabel(kParamInputLabelLabel);
                param->setHint(kParamInputLabelHint);
                param->setDefault("");
                param->setAnimates(false);
                if (page) {
                    page->addChild(*param);
                }
                if (group) {
                    param->setParent(*group);
                }
            }
            {
                StringParamDescriptor* param = desc.defineStringParam(kParamInputHint + nb);
                param->setLabel(kParamInputHintLabel);
                param->setDefault("");
                param->setAnimates(false);
                if (page) {
                    page->addChild(*param);
                }
                if (group) {
                    param->setParent(*group);
                }
            }
        }

        // boundingBox
        {
            ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamBBox);
            param->setLabel(kParamBBoxLabel);
            param->setHint(kParamBBoxHint);
            assert(param->getNOptions() == (int)ShadertoyPlugin::eBBoxDefault);
            param->appendOption(kParamBBoxOptionDefault);
            assert(param->getNOptions() == (int)ShadertoyPlugin::eBBoxFormat);
            param->appendOption(kParamBBoxOptionFormat);
            //assert(param->getNOptions() == (int)eBBoxSize);
            //param->appendOption(kParamBBoxOptionSize, kParamBBoxOptionSizeHint);
            assert(param->getNOptions() == (int)ShadertoyPlugin::eBBoxUnion);
            param->appendOption(kParamBBoxOptionUnion);
            assert(param->getNOptions() == (int)ShadertoyPlugin::eBBoxIntersection);
            param->appendOption(kParamBBoxOptionIntersection);
            assert(param->getNOptions() == (int)ShadertoyPlugin::eBBoxIChannel);
            for (unsigned i = 0; i < NBINPUTS; ++i) {
                string nb = unsignedToString(i);
                param->appendOption(string(kParamBBoxOptionIChannel) + nb, string(kParamBBoxOptionIChannelHint) + nb + '.', string(kParamBBoxOptionIChannelEnum) + nb);
            }
            param->setAnimates(true);
            param->setDefault( (int)ShadertoyPlugin::eBBoxDefault );
            if (page) {
                page->addChild(*param);
            }
            if (group) {
                param->setParent(*group);
            }
        }

        // format
        {
            ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamFormat);
            param->setLabel(kParamFormatLabel);
            assert(param->getNOptions() == eParamFormatPCVideo);
            param->appendOption(kParamFormatPCVideoLabel, "", kParamFormatPCVideo);
            assert(param->getNOptions() == eParamFormatNTSC);
            param->appendOption(kParamFormatNTSCLabel, "", kParamFormatNTSC);
            assert(param->getNOptions() == eParamFormatPAL);
            param->appendOption(kParamFormatPALLabel, "", kParamFormatPAL);
            assert(param->getNOptions() == eParamFormatNTSC169);
            param->appendOption(kParamFormatNTSC169Label, "", kParamFormatNTSC169);
            assert(param->getNOptions() == eParamFormatPAL169);
            param->appendOption(kParamFormatPAL169Label, "", kParamFormatPAL169);
            assert(param->getNOptions() == eParamFormatHD720);
            param->appendOption(kParamFormatHD720Label, "", kParamFormatHD720);
            assert(param->getNOptions() == eParamFormatHD);
            param->appendOption(kParamFormatHDLabel, "", kParamFormatHD);
            assert(param->getNOptions() == eParamFormatUHD4K);
            param->appendOption(kParamFormatUHD4KLabel, "", kParamFormatUHD4K);
            assert(param->getNOptions() == eParamFormat1kSuper35);
            param->appendOption(kParamFormat1kSuper35Label, "", kParamFormat1kSuper35);
            assert(param->getNOptions() == eParamFormat1kCinemascope);
            param->appendOption(kParamFormat1kCinemascopeLabel, "", kParamFormat1kCinemascope);
            assert(param->getNOptions() == eParamFormat2kSuper35);
            param->appendOption(kParamFormat2kSuper35Label, "", kParamFormat2kSuper35);
            assert(param->getNOptions() == eParamFormat2kCinemascope);
            param->appendOption(kParamFormat2kCinemascopeLabel, "", kParamFormat2kCinemascope);
            assert(param->getNOptions() == eParamFormat2kDCP);
            param->appendOption(kParamFormat2kDCPLabel, "", kParamFormat2kDCP);
            assert(param->getNOptions() == eParamFormat4kSuper35);
            param->appendOption(kParamFormat4kSuper35Label, "", kParamFormat4kSuper35);
            assert(param->getNOptions() == eParamFormat4kCinemascope);
            param->appendOption(kParamFormat4kCinemascopeLabel, "", kParamFormat4kCinemascope);
            assert(param->getNOptions() == eParamFormat4kDCP);
            param->appendOption(kParamFormat4kDCPLabel, "", kParamFormat4kDCP);
            assert(param->getNOptions() == eParamFormatSquare256);
            param->appendOption(kParamFormatSquare256Label, "", kParamFormatSquare256);
            assert(param->getNOptions() == eParamFormatSquare512);
            param->appendOption(kParamFormatSquare512Label, "", kParamFormatSquare512);
            assert(param->getNOptions() == eParamFormatSquare1k);
            param->appendOption(kParamFormatSquare1kLabel, "", kParamFormatSquare1k);
            assert(param->getNOptions() == eParamFormatSquare2k);
            param->appendOption(kParamFormatSquare2kLabel, "", kParamFormatSquare2k);
            param->setDefault(eParamFormatPCVideo);
            param->setHint(kParamFormatHint);
            param->setAnimates(false);
            desc.addClipPreferencesSlaveParam(*param);
            if (page) {
                page->addChild(*param);
            }
            if (group) {
                param->setParent(*group);
            }
        }

        {
            // two secret parameters for Natron's format handling
            int w = 0, h = 0;
            double par = -1.;
            getFormatResolution(eParamFormatPCVideo, &w, &h, &par);
            assert(par != -1);
            {
                Int2DParamDescriptor* param = desc.defineInt2DParam(kParamFormatSize);
                param->setLabel(kParamFormatSizeLabel);
                param->setHint(kParamFormatSizeHint);
                param->setIsSecretAndDisabled(true);
                param->setDefault(w, h);
                if (page) {
                    page->addChild(*param);
                }
                if (group) {
                    param->setParent(*group);
                }
            }

            {
                DoubleParamDescriptor* param = desc.defineDoubleParam(kParamFormatPAR);
                param->setLabel(kParamFormatPARLabel);
                param->setHint(kParamFormatPARHint);
                param->setIsSecretAndDisabled(true);
                param->setRange(0., DBL_MAX);
                param->setDisplayRange(0.5, 2.);
                param->setDefault(par);
                if (page) {
                    page->addChild(*param);
                }
                if (group) {
                    param->setParent(*group);
                }
            }
        }

        {
            BooleanParamDescriptor* param = desc.defineBooleanParam(kParamMouseParams);
            param->setLabel(kParamMouseParamsLabel);
            param->setHint(kParamMouseParamsHint);
            param->setDefault(true);
            param->setAnimates(false);
            if (page) {
                page->addChild(*param);
            }
            if (group) {
                param->setParent(*group);
            }
        }

        {
            RGBAParamDescriptor* param = desc.defineRGBAParam(kParamDate);
            param->setLabel(kParamDateLabel);
            param->setHint(kParamDateHint);
            param->setDefault(1970., 0., 1., 0.);
            param->setRange(0, 0, 1, 0, 9999, 11, 31, 24*60*60);
            param->setDisplayRange(0, 0, 1, 0, 9999, 11, 31, 24*60*60);
            param->setDimensionLabels("y", "m", "d", "s");
            param->setAnimates(true);
            if (page) {
                page->addChild(*param);
            }
            if (group) {
                param->setParent(*group);
            }
        }

        {
            GroupParamDescriptor* sgroup = desc.defineGroupParam(kGroupExtraParameters);
            if (sgroup) {
                sgroup->setLabel(kGroupExtraParametersLabel);
                sgroup->setHint(kGroupExtraParametersHint);
                sgroup->setOpen(false);
                if (page) {
                    page->addChild(*sgroup);
                }
                if (group) {
                    sgroup->setParent(*group);
                }
            }

            {
                IntParamDescriptor* param = desc.defineIntParam(kParamCount);
                param->setLabel(kParamCountLabel);
                param->setHint(kParamCountHint);
                param->setRange(0, nbuniforms);
                param->setDisplayRange(0, nbuniforms);
                param->setAnimates(false);
                if (page) {
                    page->addChild(*param);
                }
                if (sgroup) {
                    param->setParent(*sgroup);
                }
            }

            for (unsigned i = 0; i < nbuniforms; ++i) {
                // generate the number string
                string nb = unsignedToString(i);
                GroupParamDescriptor* pgroup = desc.defineGroupParam(kGroupParameter + nb);
                if (pgroup) {
                    pgroup->setLabel(kGroupParameterLabel + nb);
                    pgroup->setOpen(false);
                    if (page) {
                        page->addChild(*pgroup);
                    }
                    if (sgroup) {
                        pgroup->setParent(*sgroup);
                    }
                }

                {
                    ChoiceParamDescriptor* param = desc.defineChoiceParam(string(kParamType) + nb);
                    param->setLabel(kParamTypeLabel);
                    param->setHint(kParamTypeHint);
                    assert(param->getNOptions() == ShadertoyPlugin::eUniformTypeNone);
                    param->appendOption(kParamTypeOptionNone);
                    assert(param->getNOptions() == ShadertoyPlugin::eUniformTypeBool);
                    param->appendOption(kParamTypeOptionBool);
                    assert(param->getNOptions() == ShadertoyPlugin::eUniformTypeInt);
                    param->appendOption(kParamTypeOptionInt);
                    assert(param->getNOptions() == ShadertoyPlugin::eUniformTypeFloat);
                    param->appendOption(kParamTypeOptionFloat);
                    assert(param->getNOptions() == ShadertoyPlugin::eUniformTypeVec2);
                    param->appendOption(kParamTypeOptionVec2);
                    assert(param->getNOptions() == ShadertoyPlugin::eUniformTypeVec3);
                    param->appendOption(kParamTypeOptionVec3);
                    assert(param->getNOptions() == ShadertoyPlugin::eUniformTypeVec4);
                    param->appendOption(kParamTypeOptionVec4);
                    param->setEvaluateOnChange(true);
                    param->setAnimates(false);
                    param->setLayoutHint(eLayoutHintNoNewLine, 1);
                    if (page) {
                        page->addChild(*param);
                    }
                    if (pgroup) {
                        param->setParent(*pgroup);
                    }
                }
                {
                    StringParamDescriptor* param = desc.defineStringParam(string(kParamName) + nb);
                    param->setLabel(kParamNameLabel);
                    param->setHint(kParamNameHint);
                    param->setEvaluateOnChange(true);
                    param->setAnimates(false);
                    param->setLayoutHint(eLayoutHintNoNewLine, 1);
                    if (page) {
                        page->addChild(*param);
                    }
                    if (pgroup) {
                        param->setParent(*pgroup);
                    }
                }
                {
                    StringParamDescriptor* param = desc.defineStringParam(string(kParamLabel) + nb);
                    param->setLabel(kParamLabelLabel);
                    param->setHint(kParamLabelHint);
                    param->setEvaluateOnChange(false);
                    param->setAnimates(false);
                    if (page) {
                        page->addChild(*param);
                    }
                    if (pgroup) {
                        param->setParent(*pgroup);
                    }
                }
                {
                    StringParamDescriptor* param = desc.defineStringParam(string(kParamHint) + nb);
                    param->setLabel(kParamHintLabel);
                    param->setHint(kParamHintHint);
                    param->setEvaluateOnChange(false);
                    param->setAnimates(false);
                    if (page) {
                        page->addChild(*param);
                    }
                    if (pgroup) {
                        param->setParent(*pgroup);
                    }
                }
                defineBoolean(desc, nb, page, pgroup);
                defineInt(desc, nb, page, pgroup);
                defineDouble(desc, nb, page, pgroup);
                defineDouble2D(desc, nb, page, pgroup);
                defineDouble3D(desc, nb, page, pgroup);
                defineRGBA(desc, nb, page, pgroup);
            }
        }
    }


#if defined(OFX_SUPPORTS_OPENGLRENDER) && defined(HAVE_OSMESA)
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamEnableGPU);
        param->setLabel(kParamEnableGPULabel);
        param->setHint(kParamEnableGPUHint);
        const ImageEffectHostDescription &hostDescription = *getImageEffectHostDescription();
        // Resolve never calls render with OpenGL enabled (and Resolve 19 does not even advertise OpenGL render support, see issue #69)
        if ( hostDescription.supportsOpenGLRender && (hostDescription.hostName.compare(0, 14, "DaVinciResolve") != 0) ) {
            param->setDefault(true);
            if (hostDescription.APIVersionMajor * 100 + hostDescription.APIVersionMinor < 104) {
                // Switching OpenGL render from the plugin was introduced in OFX 1.4
                param->setEnabled(false);
            }
        } else {
            param->setDefault(false);
            param->setEnabled(false);
        }

        if (page) {
            page->addChild(*param);
        }
    }
#endif
#if defined(HAVE_OSMESA)
    if ( ShadertoyPlugin::OSMesaDriverSelectable() ) {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamCPUDriver);
        param->setLabel(kParamCPUDriverLabel);
        param->setHint(kParamCPUDriverHint);
        // only the drivers of this OSMesa, in the order of the enum (each keeps its option ID): a saved
        // driver that it doesn't have renders with the default (cpuDriverOfOption())
        for (ShadertoyPlugin::CPUDriverEnum driver : ShadertoyPlugin::cpuDriverOptions()) {
            switch (driver) {
            case ShadertoyPlugin::eCPUDriverSoftPipe:
                param->appendOption(kParamCPUDriverOptionSoftPipe);
                break;
            case ShadertoyPlugin::eCPUDriverLLVMPipe:
                param->appendOption(kParamCPUDriverOptionLLVMPipe);
                break;
            case ShadertoyPlugin::eCPUDriverSWR:
                param->appendOption(kParamCPUDriverOptionSWR);
                break;
            }
        }
        param->setDefault( ShadertoyPlugin::cpuDriverDefaultOption() );
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }

#endif

    {
        PushButtonParamDescriptor* param = desc.definePushButtonParam(kParamRendererInfo);
        param->setLabel(kParamRendererInfoLabel);
        param->setHint(kParamRendererInfoHint);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        PushButtonParamDescriptor* param = desc.definePushButtonParam(kParamHelp);
        param->setLabel(kParamHelpLabel);
        param->setHint(kParamHelpHint);
        if (page) {
            page->addChild(*param);
        }
    }
} // ShadertoyPluginFactory::describeInContext

ImageEffect*
ShadertoyPluginFactory::createInstance(OfxImageEffectHandle handle,
                                       ContextEnum /*context*/)
{
    return new ShadertoyPlugin(handle);
}

static ShadertoyPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

#endif // OFX_SUPPORTS_OPENGLRENDER

} // namespace Shadertoy
